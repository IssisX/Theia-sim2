#include "jni/host.h"

#include <pthread.h>
#include <sys/resource.h>
#include <vulkan/vulkan_android.h>

#include <algorithm>
#include <chrono>

#include "core/log.h"

namespace theia {

using Clock = std::chrono::steady_clock;  // the same clock Choreographer counts by

namespace {
// When a picture begun now is meant to appear: at the first refresh of the display that Android still takes it for when
// it takes `time` to be ready. 0 when Android names none.
int64_t momentFor(const AChoreographerFrameCallbackData* data, int64_t time) {
    const int64_t ready = AChoreographerFrameCallbackData_getFrameTimeNanos(data) + time;
    int64_t moment = 0;
    for (size_t i = 0, n = AChoreographerFrameCallbackData_getFrameTimelinesLength(data); i < n; ++i) {
        // Half a refresh of the fastest panel earlier is still after the refresh before.
        moment = AChoreographerFrameCallbackData_getFrameTimelineExpectedPresentationTimeNanos(data, i) - 4'000'000;
        if (AChoreographerFrameCallbackData_getFrameTimelineDeadlineNanos(data, i) >= ready) break;
    }
    return moment;
}
}  // namespace

Host::Host(const Engine::Options& options) : engine_(options) {
    std::promise<void> started;
    std::future<void> ready = started.get_future();
    thread_ = std::thread([this, p = std::move(started)]() mutable { run(std::move(p)); });
    ready.wait();  // the looper exists; GPU setup goes on in the background
}

Host::~Host() {
    quit_ = true;
    ALooper_wake(looper_);
    thread_.join();
    ALooper_release(looper_);
}

std::string Host::failure() const {
    {
        std::lock_guard lock(mutex_);
        if (!initError_.empty()) return initError_;
    }
    return engine_.published().failure;
}

bool Host::answers() const {
    std::lock_guard lock(mutex_);
    return initError_.empty();
}

void Host::setWindow(ANativeWindow* window, uint32_t width, uint32_t height, float pxPerDp) {
    std::unique_lock lock(mutex_);
    if (retarget_ && wanted_.window) ANativeWindow_release(wanted_.window);  // was never picked up
    wanted_ = {window, width, height, pxPerDp};
    retarget_ = true;
    ALooper_wake(looper_);
    released_.wait(lock, [&] { return !window_ || window_ == window; });
}

// Stops drawing into the current window and gives it back.
void Host::letGo(std::unique_lock<std::mutex>& lock) {
    if (!window_) return;
    lock.unlock();
    if (usable_) engine_.detachSurface();
    lock.lock();
    ANativeWindow_release(window_);
    window_ = nullptr;
    frameRate_ = 0;
    released_.notify_all();
}

void Host::retarget() {
    std::unique_lock lock(mutex_);
    if (!retarget_) return;
    const bool same = wanted_.window && wanted_.window == window_;
    if (same) ANativeWindow_release(wanted_.window);  // already held
    else letGo(lock);
    // What is wanted may have changed while the old window was being released.
    const Target t = wanted_;
    retarget_ = false;
    if (!same) window_ = t.window;
    lock.unlock();
    if (!t.window) woken_ = true;  // a run may go on without one
    if (!t.window || !usable_) return;
    if (same) {
        engine_.resize(t.width, t.height, t.pxPerDp);
    } else {
        VkAndroidSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
        ci.window = t.window;
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        if (const VkResult r = vkCreateAndroidSurfaceKHR(engine_.device().instance(), &ci, nullptr, &surface); r != VK_SUCCESS) {
            THEIA_LOGE("vkCreateAndroidSurfaceKHR failed: %d", int(r));
            return;
        }
        if (!engine_.attachSurface(surface, t.width, t.height, t.pxPerDp)) {
            giveUp();
            return;
        }
    }
    schedule();
}

void Host::giveUp() {
    THEIA_LOGE("GPU setup failed: %s", engine_.error().c_str());
    usable_ = false;
    std::lock_guard lock(mutex_);
    initError_ = engine_.error();
}

void Host::run(std::promise<void> started) {
    pthread_setname_np(pthread_self(), "theia-render");
    setpriority(PRIO_PROCESS, 0, -8);  // display priority: late frames are visible
    looper_ = ALooper_prepare(0);
    ALooper_acquire(looper_);
    choreographer_ = AChoreographer_getInstance();
    engine_.setWake([this] {
        woken_ = true;
        ALooper_wake(looper_);
    });
    started.set_value();

    usable_ = engine_.init({VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME}, true);
    if (!usable_) giveUp();
    while (!quit_) {
        retarget();
        const bool woken = woken_.exchange(false);
        int waitMs = -1;
        if (window_) {
            if (woken) {
                if (engine_.dozes()) nextDue_ = 0;  // what somebody has just done is not to wait for its turn
                schedule();
            }
        } else if (usable_ && (woken || working_)) {
            // No display to keep up with: the engine paces itself by waiting for the GPU.
            const auto began = Clock::now();
            working_ = engine_.frame(std::chrono::duration<double>(began.time_since_epoch()).count());
            const auto left = std::chrono::duration<double>(engine_.rest()) - (Clock::now() - began);
            if (working_) waitMs = std::max(0, int(std::chrono::duration<double, std::milli>(left).count()));
        }
        ALooper_pollOnce(waitMs, nullptr, nullptr, nullptr);  // also runs onVsync()
    }
    std::unique_lock lock(mutex_);
    letGo(lock);
    if (retarget_ && wanted_.window) ANativeWindow_release(wanted_.window);
}

void Host::schedule() {
    if (scheduled_ || !usable_ || !window_) return;
    scheduled_ = true;
    AChoreographer_postVsyncCallback(
        choreographer_,
        [](const AChoreographerFrameCallbackData* data, void* self) { static_cast<Host*>(self)->onVsync(data); }, this);
}

void Host::onVsync(const AChoreographerFrameCallbackData* data) {
    scheduled_ = false;
    if (!window_) return;
    const int64_t t = AChoreographerFrameCallbackData_getFrameTimeNanos(data);
    // On a panel that refreshes faster than we draw, wait for the refresh the next frame is due at.
    if (t < nextDue_ - 2'000'000) {
        schedule();
        return;
    }
    const auto period = [this] { return int64_t(1.0e9 / engine_.targetFps()); };
    const bool more = engine_.frame(double(t) * 1.0e-9, momentFor(data, int64_t(double(period()) * engine_.patience())));
    nextDue_ = t - nextDue_ > period() ? t + period() : nextDue_ + period();  // at the rate that this picture has led to
    // Lets the panel slow down with us, but not the menus, which keep its pace.
    if (const float fps = engine_.targetFps(), rate = fps < 40 ? 60.0f : fps; rate != frameRate_) {
        frameRate_ = rate;
        ANativeWindow_setFrameRateWithChangeStrategy(window_, rate, ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_DEFAULT,
                                                     ANATIVEWINDOW_CHANGE_FRAME_RATE_ONLY_IF_SEAMLESS);
    }
    if (more) schedule();
}

}  // namespace theia

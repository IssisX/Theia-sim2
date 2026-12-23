#include "jni/host.h"

#include <pthread.h>
#include <sys/resource.h>
#include <vulkan/vulkan_android.h>

#include "core/log.h"

namespace theia {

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

void Host::runNow(std::function<void()> task) {
    {
        std::lock_guard lock(mutex_);
        tasks_.push_back(std::move(task));
    }
    ALooper_wake(looper_);
}

void Host::setWindow(ANativeWindow* window, uint32_t width, uint32_t height, float pxPerDp) {
    std::promise<void> done;
    std::future<void> finished = done.get_future();
    runNow([&] {
        if (window == window_ && window_) {
            ANativeWindow_release(window);  // already held
            if (usable_) engine_.resize(width, height);
        } else {
            releaseWindow();
            window_ = window;
            if (window_ && usable_) {
                VkAndroidSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
                ci.window = window_;
                VkSurfaceKHR surface = VK_NULL_HANDLE;
                const VkResult r = vkCreateAndroidSurfaceKHR(engine_.device().instance(), &ci, nullptr, &surface);
                if (r == VK_SUCCESS) engine_.attachSurface(surface, width, height, pxPerDp);
                else THEIA_LOGE("vkCreateAndroidSurfaceKHR failed: %d", int(r));
            }
        }
        schedule();
        done.set_value();
    });
    finished.wait();
}

void Host::releaseWindow() {
    if (!window_) return;
    if (usable_) engine_.detachSurface();
    ANativeWindow_release(window_);
    window_ = nullptr;
    frameRate_ = 0;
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
    if (!usable_) {
        THEIA_LOGE("GPU setup failed: %s", engine_.error().c_str());
        std::lock_guard lock(mutex_);
        initError_ = engine_.error();
    }
    while (!quit_) {
        std::vector<std::function<void()>> tasks;
        {
            std::lock_guard lock(mutex_);
            tasks.swap(tasks_);
        }
        for (auto& t : tasks) t();
        if (woken_.exchange(false)) schedule();
        ALooper_pollOnce(-1, nullptr, nullptr, nullptr);  // also runs onVsync()
    }
    releaseWindow();
}

void Host::schedule() {
    if (scheduled_ || !usable_ || !window_) return;
    scheduled_ = true;
    AChoreographer_postFrameCallback64(
        choreographer_, [](int64_t t, void* self) { static_cast<Host*>(self)->onVsync(t); }, this);
}

void Host::onVsync(int64_t t) {
    scheduled_ = false;
    if (!window_) return;
    // On a panel that refreshes faster than we draw, wait for the refresh the next frame is due at.
    const int64_t period = int64_t(1.0e9 / engine_.targetFps());
    if (t < nextDue_ - 2'000'000) {
        schedule();
        return;
    }
    nextDue_ = t - nextDue_ > period ? t + period : nextDue_ + period;
    const bool more = engine_.frame(double(t) * 1.0e-9);
    if (const float fps = engine_.targetFps(); fps != frameRate_) {
        frameRate_ = fps;  // lets the panel slow down with us
        ANativeWindow_setFrameRateWithChangeStrategy(window_, fps, ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_DEFAULT,
                                                     ANATIVEWINDOW_CHANGE_FRAME_RATE_ONLY_IF_SEAMLESS);
    }
    if (more) schedule();
}

}  // namespace theia

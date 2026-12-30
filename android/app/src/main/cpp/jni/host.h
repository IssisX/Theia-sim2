// Owns the engine, its render thread and the Android window it draws into.
#pragma once
#include <android/choreographer.h>
#include <android/looper.h>
#include <android/native_window.h>

#include <atomic>
#include <condition_variable>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

#include "engine/engine.h"

namespace theia {

class Host {
public:
    explicit Host(const Engine::Options& options);
    ~Host();

    Engine& engine() { return engine_; }
    // Empty while everything works.
    std::string failure() const;
    // False when the engine never came up: then nothing that is posted to it gets done. One that has lost the GPU still
    // hands over what it has recorded.
    bool answers() const;

    // Takes over the caller's reference to `window`; null means there is nothing to draw into.
    // Waits until the render thread has let go of the previous window, because Android frees it
    // right after the call returns. Never waits for GPU setup.
    void setWindow(ANativeWindow* window, uint32_t width, uint32_t height, float pxPerDp);

private:
    struct Target {
        ANativeWindow* window = nullptr;
        uint32_t width = 0, height = 0;
        float pxPerDp = 1;
    };
    void run(std::promise<void> started);
    void giveUp();
    void retarget();
    void letGo(std::unique_lock<std::mutex>& lock);
    void schedule();
    void onVsync(const AChoreographerFrameCallbackData* data);

    Engine engine_;
    mutable std::mutex mutex_;
    std::condition_variable released_;
    std::string initError_;            // under mutex_
    Target wanted_;                    // under mutex_, waiting for the render thread while retarget_
    bool retarget_ = false;            // under mutex_
    ANativeWindow* window_ = nullptr;  // written by the render thread, under mutex_
    std::atomic<bool> quit_{false}, woken_{false};
    ALooper* looper_ = nullptr;

    // Render thread only.
    AChoreographer* choreographer_ = nullptr;
    bool scheduled_ = false, usable_ = false;
    bool working_ = false;  // a run goes on without a window
    int64_t nextDue_ = 0;
    std::vector<Refresh> offers_;
    float frameRate_ = 0;

    std::thread thread_;
};

}  // namespace theia

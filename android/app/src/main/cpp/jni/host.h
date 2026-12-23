// Owns the engine, its render thread and the Android window it draws into.
#pragma once
#include <android/choreographer.h>
#include <android/looper.h>
#include <android/native_window.h>

#include <atomic>
#include <functional>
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

    // Takes over the caller's reference to `window`. Blocks until the render thread has let go
    // of the previous window, because Android frees it right after the call returns.
    void setWindow(ANativeWindow* window, uint32_t width, uint32_t height, float pxPerDp);

private:
    void run(std::promise<void> started);
    void runNow(std::function<void()> task);  // on the render thread, before the next frame
    void schedule();
    void onVsync(int64_t frameTimeNs);
    void releaseWindow();

    Engine engine_;
    mutable std::mutex mutex_;
    std::vector<std::function<void()>> tasks_;
    std::string initError_;
    std::atomic<bool> quit_{false}, woken_{false};
    ALooper* looper_ = nullptr;

    // Render thread only.
    AChoreographer* choreographer_ = nullptr;
    ANativeWindow* window_ = nullptr;
    bool scheduled_ = false, usable_ = false;
    int64_t nextDue_ = 0;
    float frameRate_ = 0;

    std::thread thread_;
};

}  // namespace theia

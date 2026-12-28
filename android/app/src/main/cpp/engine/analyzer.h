// Worker thread that turns recorded snapshots into clumps, outcomes and collision events.
#pragma once
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include "core/recorder.h"

namespace theia {

class Analyzer {
public:
    struct Result {
        uint64_t serial = 0;
        double time = 0;
        Analysis analysis;
        std::optional<ImpactEvent> event;
    };

    Analyzer();
    ~Analyzer();

    // Starts a new run. Queued work and unread results of the old one are dropped.
    void reset(std::vector<uint32_t> material, float particleMass, bool measuredRock, bool small);
    // Same, but continues the identities found in `from`.
    void resume(std::vector<uint32_t> material, float particleMass, bool measuredRock, bool small, const Snapshot& from);

    void submit(const Snapshot& s);
    bool poll(Result& out);
    bool idle() const;
    void waitIdle() const;  // tests and shutdown

private:
    struct Job {
        uint64_t serial;
        double time, dissipated;
        Vec3f shock;
        std::shared_ptr<uint32_t[]> words;
    };
    void clear(std::unique_lock<std::mutex>& lock);
    void run();

    mutable std::mutex mutex_;
    mutable std::condition_variable wake_, done_;
    std::deque<Job> jobs_;
    std::deque<Result> results_;
    bool busy_ = false, stop_ = false;

    // Touched by the worker, or by others only while it is idle.
    size_t particles_ = 0;
    ClumpFinder finder_;
    EventDetector detector_;
    ParticleFrame frame_;
    std::thread thread_;
};

}  // namespace theia

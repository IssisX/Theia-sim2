#include "engine/analyzer.h"

#include "core/snapshot.h"

namespace theia {

Analyzer::Analyzer() : thread_([this] { run(); }) {}

Analyzer::~Analyzer() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
        jobs_.clear();
    }
    wake_.notify_one();
    thread_.join();
}

void Analyzer::clear(std::unique_lock<std::mutex>& lock) {
    jobs_.clear();
    done_.wait(lock, [this] { return !busy_; });
    results_.clear();
}

void Analyzer::reset(std::vector<uint32_t> material, float particleMass, bool measuredRock, bool small) {
    std::unique_lock lock(mutex_);
    clear(lock);
    particles_ = material.size();
    finder_.reset(material, particleMass, measuredRock, small);
    detector_.reset();
}

void Analyzer::resume(std::vector<uint32_t> material, float particleMass, bool measuredRock, bool small, const Snapshot& from) {
    std::unique_lock lock(mutex_);
    clear(lock);
    particles_ = material.size();
    finder_.reset(material, particleMass, measuredRock, small);
    std::vector<uint8_t> membership(particles_);
    for (size_t i = 0; i < particles_; ++i) membership[i] = uint8_t(from.words[i * SNAPSHOT_WORDS + 5] >> 24);
    finder_.restore(membership, from.clumps);
    Analysis a;
    a.clumps = from.clumps;
    a.outcome = from.outcome;
    detector_.restore(from.time, double(from.state.dissipated) + from.state.dissipatedLo, a);
}

void Analyzer::submit(const Snapshot& s) {
    {
        std::lock_guard lock(mutex_);
        jobs_.push_back({s.serial, s.time, double(s.state.dissipated) + s.state.dissipatedLo,
                         {s.state.shockX, s.state.shockY, s.state.shockZ}, s.words});
    }
    wake_.notify_one();
}

bool Analyzer::poll(Result& out) {
    std::lock_guard lock(mutex_);
    if (results_.empty()) return false;
    out = std::move(results_.front());
    results_.pop_front();
    return true;
}

bool Analyzer::idle() const {
    std::lock_guard lock(mutex_);
    return jobs_.empty() && !busy_ && results_.empty();
}

void Analyzer::waitIdle() const {
    std::unique_lock lock(mutex_);
    done_.wait(lock, [this] { return jobs_.empty() && !busy_; });
}

void Analyzer::run() {
    std::unique_lock lock(mutex_);
    while (true) {
        wake_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
        if (stop_) return;
        const Job job = std::move(jobs_.front());
        jobs_.pop_front();
        busy_ = true;
        lock.unlock();

        Result r;
        r.serial = job.serial;
        r.time = job.time;
        decodeSnapshot({job.words.get(), particles_ * SNAPSHOT_WORDS}, frame_);
        finder_.analyze(frame_, r.analysis);
        ImpactEvent event;
        if (detector_.feed(job.time, job.dissipated, job.shock, r.analysis, event)) r.event = event;

        lock.lock();
        results_.push_back(std::move(r));
        busy_ = false;
        done_.notify_all();
    }
}

}  // namespace theia

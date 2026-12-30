#include "engine/analyzer.h"

#include "core/snapshot.h"

namespace theia {
namespace {
double dissipated(const gpu::SimState& s) { return double(s.dissipated) + s.dissipatedLo; }
}  // namespace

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

void Analyzer::reset(std::vector<uint32_t> material, const gpu::SimConfig& solver, const Staging& staging) {
    std::unique_lock lock(mutex_);
    clear(lock);
    particles_ = material.size();
    rhoScale_ = solver.rhoScale;
    galaxies_ = staging.params.galaxies();
    if (galaxies_) return galaxyWatch_.reset(staging, material);
    scene_ = staging.params.scene();
    if (scene_) return watch_.reset(staging, material, solver.particleMass);
    finder_.reset(material, solver.particleMass, staging.params.measured(), staging.params.small());
    detector_.reset();
}

void Analyzer::resume(std::vector<uint32_t> material, const gpu::SimConfig& solver, const Staging& staging, const Snapshot& from) {
    reset(std::move(material), solver, staging);
    std::lock_guard lock(mutex_);  // with nothing to do the worker leaves all of this alone
    std::vector<uint8_t> membership(particles_);
    for (size_t i = 0; i < particles_; ++i) membership[i] = uint8_t(from.words[i * SNAPSHOT_WORDS + 5] >> 24);
    Analysis a;
    a.clumps = from.clumps;
    a.outcome = from.outcome;
    if (galaxies_) return galaxyWatch_.restore(from.time, membership, a);
    if (scene_) return watch_.restore(from.time, dissipated(from.state), membership, a);
    finder_.restore(membership, from.clumps);
    detector_.restore(from.time, dissipated(from.state), a);
}

void Analyzer::submit(const Snapshot& s) {
    {
        std::lock_guard lock(mutex_);
        jobs_.push_back({s.serial, s.time, s.state, s.words});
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
        decodeSnapshot({job.words.get(), particles_ * SNAPSHOT_WORDS}, frame_, rhoScale_);
        if (galaxies_) galaxyWatch_.analyze(job.time, frame_, r.analysis);
        else if (scene_) watch_.analyze(frame_, job.state.hole, r.analysis);
        else finder_.analyze(frame_, r.analysis);
        const Vec3f shock{job.state.shockX, job.state.shockY, job.state.shockZ};
        ImpactEvent event;
        if (galaxies_  ? galaxyWatch_.feed(job.time, r.analysis, event)
            : scene_   ? watch_.feed(job.time, dissipated(job.state), shock, r.analysis, event)
                       : detector_.feed(job.time, dissipated(job.state), shock, r.analysis, event)) r.event = event;

        lock.lock();
        results_.push_back(std::move(r));
        busy_ = false;
        done_.notify_all();
    }
}

}  // namespace theia

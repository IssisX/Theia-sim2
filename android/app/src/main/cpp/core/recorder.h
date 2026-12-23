// In-memory flight recorder. Keeps evenly spaced snapshots inside a fixed memory budget: when
// it fills up, every other snapshot is dropped and the recording interval doubles.
#pragma once
#include <memory>
#include <vector>

#include "core/analysis.h"
#include "shared/gpu_types.h"

namespace theia {

struct Snapshot {
    double time = 0;
    gpu::SimState state{};             // telemetry at that instant
    std::shared_ptr<uint32_t[]> words; // SNAPSHOT_WORDS per particle
    uint64_t serial = 0;               // unique for the recorder's lifetime
    bool pinned = false;               // bookmarked: survives thinning
    bool analyzed = false;
    std::vector<Clump> clumps;
    Outcome outcome;
};

class Recorder {
public:
    void reset(uint32_t particles, size_t budgetBytes, double interval);

    // Copies one snapshot. Returns true when the history was thinned, which doubles interval().
    bool append(double time, const gpu::SimState& state, const uint32_t* words);
    // Drops everything later than `time`, for branching.
    void truncate(double time);
    void pinNearest(double time);

    double interval() const { return interval_; }
    bool empty() const { return items_.empty(); }
    size_t size() const { return items_.size(); }
    const Snapshot& operator[](size_t i) const { return items_[i]; }
    const Snapshot& back() const { return items_.back(); }
    double startTime() const { return items_.empty() ? 0.0 : items_.front().time; }
    double endTime() const { return items_.empty() ? 0.0 : items_.back().time; }
    size_t bytesPerSnapshot() const { return size_t(particles_) * SNAPSHOT_WORDS * 4; }
    size_t bytes() const { return items_.size() * bytesPerSnapshot(); }
    Snapshot* find(uint64_t serial);

    // Index of the last snapshot at or before `time` (0 when `time` precedes the recording).
    size_t indexAt(double time) const;
    // The pair of snapshots around `time` and the fraction between them.
    struct Bracket {
        size_t a = 0, b = 0;
        double fraction = 0, duration = 0;
    };
    Bracket bracket(double time) const;

private:
    std::shared_ptr<uint32_t[]> takeBlock();
    void recycle(Snapshot& s);

    uint32_t particles_ = 0;
    size_t capacity_ = 0;
    double interval_ = 0;
    uint64_t nextSerial_ = 1;
    std::vector<Snapshot> items_;
    std::vector<std::shared_ptr<uint32_t[]>> spare_;  // recycled blocks, so recording never allocates once warm
};

}  // namespace theia

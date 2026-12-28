// Flight recorder. Keeps evenly spaced snapshots inside a fixed budget of storage or memory: when
// it fills up, every other snapshot is dropped and the recording interval doubles.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/analysis.h"
#include "core/blasts.h"
#include "core/block_store.h"
#include "shared/render_types.h"

namespace theia {

// How a recorded moment notes the last shock front of a particle, see front.glsl.
enum class Fronts : uint8_t { None = FRONTS_NONE, Short = FRONTS_SHORT, Noted = FRONTS_NOTED };

struct Snapshot {
    double time = 0;
    gpu::SimState state{};             // telemetry at that instant
    std::shared_ptr<uint32_t[]> words; // see core/snapshot.h
    uint64_t serial = 0;               // unique for the recorder's lifetime
    bool pinned = false;               // of a hit: survives thinning
    bool analyzed = false;
    Fronts fronts = Fronts::Noted;
    BlastWatch::Mark watch;            // where the watch for blasts stood then
    bool spilled = false;              // lives in RAM because the storage had no block for it
    std::vector<Clump> clumps;
    Outcome outcome;
};

class Recorder {
public:
    struct Budget {
        size_t memory = 0;    // bytes
        std::string folder;   // where the recording may use storage instead, empty = nowhere
        size_t storage = 0;   // bytes; less when little is free, and never less than `memory` allows
    };
    void reset(uint32_t particles, const Budget& budget, double interval, uint32_t words = SNAPSHOT_WORDS);  // per particle

    // Takes over the moments of a saved run, right after a reset. What is appended goes on behind them.
    void adopt(std::vector<Snapshot> moments);
    // Copies one snapshot, of small worlds with the stress of all particles behind it. Returns true when the history was
    // thinned, which doubles interval().
    bool append(double time, const gpu::SimState& state, const uint32_t* words, const BlastWatch::Mark& watch = {},
                const uint32_t* stress = nullptr);
    // Drops everything later than `time`, for branching.
    void truncate(double time);
    void pinNearest(double time);
    // All from `from` on, unless so many are pinned that the rest would get too little room.
    void pinSince(double from);

    double interval() const { return interval_; }
    bool empty() const { return items_.empty(); }
    size_t size() const { return items_.size(); }
    const Snapshot& operator[](size_t i) const { return items_[i]; }
    const Snapshot& back() const { return items_.back(); }
    double startTime() const { return items_.empty() ? 0.0 : items_.front().time; }
    double endTime() const { return items_.empty() ? 0.0 : items_.back().time; }
    size_t bytesPerSnapshot() const { return size_t(particles_) * words_ * 4; }
    size_t bytes() const { return items_.size() * bytesPerSnapshot(); }
    bool onDisk() const { return store_ && store_->onDisk(); }
    Snapshot* find(uint64_t serial);

    // Index of the last snapshot at or before `time` (0 when `time` precedes the recording).
    size_t indexAt(double time) const;
    // The pair of snapshots around `time` and the fraction between them.
    struct Bracket {
        size_t a = 0, b = 0;
        double fraction = 0, duration = 0;
    };
    Bracket bracket(double time) const;

    // Hints for snapshots kept in storage: about to be read, or done with for now.
    void prefetch(size_t i) const { if (i < items_.size() && ours(items_[i])) store_->prefetch(items_[i].words.get()); }
    void rest(const Snapshot& s) const { if (ours(s)) store_->rest(s.words.get()); }

private:
    bool thin();
    bool ours(const Snapshot& s) const { return !s.spilled && onDisk(); }

    uint32_t particles_ = 0, words_ = SNAPSHOT_WORDS;
    size_t capacity_ = 0;
    double interval_ = 0;
    uint64_t nextSerial_ = 1;
    std::vector<Snapshot> items_;
    std::shared_ptr<BlockStore> store_;
};

}  // namespace theia

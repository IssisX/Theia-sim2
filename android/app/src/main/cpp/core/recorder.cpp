#include "core/recorder.h"

#include <algorithm>
#include <cstring>

namespace theia {
namespace {

constexpr size_t kFewest = 16;
constexpr size_t kMost = 2048;  // finer than anyone can see, and every one costs a little on each frame
constexpr size_t kLate = 8;

}  // namespace

void Recorder::reset(uint32_t particles, const Budget& budget, double interval, uint32_t words) {
    items_.clear();
    particles_ = particles;
    words_ = words;
    interval_ = interval;
    const size_t block = std::max<size_t>(bytesPerSnapshot(), 1);
    const size_t storage = storageFor(budget.folder, budget.storage);
    const bool file = storage > budget.memory;
    capacity_ = std::clamp((file ? storage : budget.memory) / block, kFewest, kMost);
    // Blocks of dropped snapshots come back late when the analyzer still reads them.
    store_ = BlockStore::create(block, capacity_ + kLate, file ? budget.folder : std::string());
}

void Recorder::adopt(std::vector<Snapshot> moments) {
    items_ = std::move(moments);
    for (Snapshot& s : items_) s.serial = nextSerial_++;
}

// Keeps the first, the last, every pinned and every second remaining snapshot.
bool Recorder::thin() {
    if (items_.size() < kFewest) return false;
    std::vector<Snapshot> kept;
    kept.reserve(items_.size());
    bool keep = true;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (keep || items_[i].pinned || i + 1 == items_.size()) kept.push_back(std::move(items_[i]));
        keep = !keep;
    }
    items_ = std::move(kept);
    interval_ *= 2.0;
    return true;
}

bool Recorder::append(double time, const gpu::SimState& state, const uint32_t* words, const BlastWatch::Mark& watch,
                      const uint32_t* stress) {
    bool thinned = items_.size() >= capacity_ && thin();
    Snapshot s;
    s.time = time;
    s.state = state;
    s.watch = watch;
    s.serial = nextSerial_++;
    s.words = store_->take();
    if (!s.words && !thinned && thin()) {  // others have filled the phone: make do with what there is
        thinned = true;
        capacity_ = std::max(items_.size() * 2, kFewest);
        s.words = store_->take();
    }
    if (!s.words) {
        s.words.reset(new uint32_t[size_t(particles_) * words_]);
        s.spilled = true;
    }
    const size_t seen = size_t(particles_) * SNAPSHOT_WORDS;
    std::memcpy(s.words.get(), words, seen * 4);
    if (stress) std::memcpy(s.words.get() + seen, stress, bytesPerSnapshot() - seen * 4);
    items_.push_back(std::move(s));
    return thinned;
}

void Recorder::truncate(double time) {
    while (!items_.empty() && items_.back().time > time) items_.pop_back();
}

void Recorder::pinNearest(double time) {
    if (items_.empty()) return;
    const Bracket b = bracket(time);
    items_[b.fraction < 0.5 ? b.a : b.b].pinned = true;
}

void Recorder::pinSince(double from) {
    size_t pinned = 0;
    for (const Snapshot& s : items_) pinned += s.pinned;
    for (size_t i = items_.size(); i-- > 0 && items_[i].time >= from && pinned < capacity_ / 3;) {
        pinned += !items_[i].pinned;
        items_[i].pinned = true;
    }
}

Snapshot* Recorder::find(uint64_t serial) {
    const auto it = std::lower_bound(items_.begin(), items_.end(), serial,
                                     [](const Snapshot& s, uint64_t v) { return s.serial < v; });
    return it != items_.end() && it->serial == serial ? &*it : nullptr;
}

size_t Recorder::indexAt(double time) const {
    const auto it = std::upper_bound(items_.begin(), items_.end(), time,
                                     [](double t, const Snapshot& s) { return t < s.time; });
    return it == items_.begin() ? 0 : size_t(it - items_.begin()) - 1;
}

Recorder::Bracket Recorder::bracket(double time) const {
    Bracket r;
    if (items_.empty()) return r;
    r.a = indexAt(time);
    r.b = std::min(r.a + 1, items_.size() - 1);
    r.duration = items_[r.b].time - items_[r.a].time;
    r.fraction = r.duration > 0 ? std::clamp((time - items_[r.a].time) / r.duration, 0.0, 1.0) : 0.0;
    return r;
}

}  // namespace theia

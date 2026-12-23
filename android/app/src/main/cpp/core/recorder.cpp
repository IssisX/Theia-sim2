#include "core/recorder.h"

#include <cstring>

namespace theia {

void Recorder::reset(uint32_t particles, size_t budgetBytes, double interval) {
    if (particles != particles_) spare_.clear();
    for (Snapshot& s : items_)
        if (particles == particles_) recycle(s);
    items_.clear();
    particles_ = particles;
    capacity_ = std::max<size_t>(budgetBytes / std::max<size_t>(bytesPerSnapshot(), 1), 16);
    interval_ = interval;
}

std::shared_ptr<uint32_t[]> Recorder::takeBlock() {
    if (!spare_.empty()) {
        std::shared_ptr<uint32_t[]> b = std::move(spare_.back());
        spare_.pop_back();
        return b;
    }
    return std::shared_ptr<uint32_t[]>(new uint32_t[size_t(particles_) * SNAPSHOT_WORDS]);
}

void Recorder::recycle(Snapshot& s) {
    // The analyzer may still be reading the block; then it is simply freed later.
    if (s.words && s.words.use_count() == 1) spare_.push_back(std::move(s.words));
    s.words.reset();
}

bool Recorder::append(double time, const gpu::SimState& state, const uint32_t* words) {
    bool thinned = false;
    if (items_.size() >= capacity_) {
        // Keep the first, the last, every pinned and every second remaining snapshot.
        std::vector<Snapshot> kept;
        kept.reserve(capacity_);
        bool keep = true;
        for (size_t i = 0; i < items_.size(); ++i) {
            Snapshot& s = items_[i];
            if (keep || s.pinned || i + 1 == items_.size()) kept.push_back(std::move(s));
            else recycle(s);
            keep = !keep;
        }
        items_ = std::move(kept);
        interval_ *= 2.0;
        thinned = true;
    }
    Snapshot s;
    s.time = time;
    s.state = state;
    s.serial = nextSerial_++;
    s.words = takeBlock();
    std::memcpy(s.words.get(), words, bytesPerSnapshot());
    items_.push_back(std::move(s));
    return thinned;
}

void Recorder::truncate(double time) {
    while (!items_.empty() && items_.back().time > time) {
        recycle(items_.back());
        items_.pop_back();
    }
}

void Recorder::pinNearest(double time) {
    if (items_.empty()) return;
    const Bracket b = bracket(time);
    items_[b.fraction < 0.5 ? b.a : b.b].pinned = true;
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

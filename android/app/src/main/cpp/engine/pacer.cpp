#include "engine/pacer.h"

#include <algorithm>
#include <cmath>

namespace theia {
namespace {

constexpr double kCapacityMemory = 0.5;  // seconds
constexpr double kLeadMemory = 0.1;
constexpr size_t kEnds = 8;

double blend(double dt, double memory) { return 1.0 - std::exp(-dt / memory); }

}  // namespace

void Pacer::begin(double dt, double way) {
    dt_ = dt;
    bound_ = capacity_ >= 0 && capacity_ * dt < way * 1.02;
    advance_ = way;
    if (!bound_) return;
    // The average of what the solver delivers, trimmed so picture and solver stay together.
    const double trim = std::min(3.0, 0.25 * capacity_);
    advance_ = std::min(way, std::clamp(capacity_ + trim * lead_, 0.5 * capacity_, 1.5 * capacity_) * dt);
}

void Pacer::handOver() {
    clock_ -= 1.0;
    arrived_ = true;
}

void Pacer::end(double progress, double made, double load, bool limited) {
    clock_ = std::clamp(clock_ + advance_, -kSlack, 1.0 + kSlack);
    since_ = arrived_ ? std::clamp(clock_, 0.0, advance_) : since_ + advance_;
    arrived_ = false;
    fresh_ = advance_ > 0 ? advance_ / (advance_ + std::max(1.0 - since_, 0.0)) : 0.0;
    lead_ += (progress - clock_ - lead_) * blend(dt_, kLeadMemory);
    if (dt_ <= 0 || (load <= 0 && !limited)) return;
    // A frame that ran out of work instead of budget shows what a full one could have done.
    const double sample = (limited ? made : made / std::min(load, 1.0)) / dt_;
    capacity_ += (sample - capacity_) * (capacity_ < 0 ? 1.0 : blend(dt_, kCapacityMemory));
}

void CycleEnds::learn(double cycle, double end, double length) {
    for (const End& e : {End{cycle - 1, end - length}, End{cycle, end}})
        if (e.cycle > known_.back().cycle) known_.push_back(e);
    // The picture is two cycles behind the latest one at most.
    while (known_.size() > kEnds && known_[kEnds].cycle <= cycle) known_.erase(known_.begin());
}

double CycleEnds::time(double cycles, double guess) const {
    size_t i = known_.size() - 1;
    while (i > 0 && known_[i].cycle > cycles) --i;
    const End& a = known_[i];
    if (cycles <= a.cycle) return a.time;
    if (i + 1 == known_.size()) return a.time + (cycles - a.cycle) * guess;
    const End& b = known_[i + 1];
    return a.time + (cycles - a.cycle) / (b.cycle - a.cycle) * (b.time - a.time);
}

double CycleEnds::way(double cycles, double time, double guess) const {
    double at = cycles;
    for (size_t i = 0; i < known_.size(); ++i) {
        if (known_[i].cycle <= at) continue;
        const double length = i > 0 ? (known_[i].time - known_[i - 1].time) / (known_[i].cycle - known_[i - 1].cycle) : guess;
        const double step = std::min(known_[i].cycle - at, time / length);
        at += step;
        time -= step * length;
    }
    return at + time / guess - cycles;
}

}  // namespace theia

#include "engine/pacer.h"

#include <algorithm>
#include <cmath>

namespace theia {
namespace {

constexpr double kCapacityMemory = 0.5;  // seconds
constexpr double kLeadMemory = 0.1;

double blend(double dt, double memory) { return 1.0 - std::exp(-dt / memory); }

}  // namespace

void Pacer::begin(double dt, double asked) {
    dt_ = dt;
    bound_ = capacity_ >= 0 && capacity_ < asked * 1.02;
    double rate = asked;
    if (bound_) {
        // The average of what the solver delivers, trimmed so picture and solver stay together.
        const double trim = std::min(3.0, 0.25 * capacity_);
        rate = std::min(asked, std::clamp(capacity_ + trim * lead_, 0.5 * capacity_, 1.5 * capacity_));
    }
    advance_ = rate * dt;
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

}  // namespace theia

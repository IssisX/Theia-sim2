#include "core/blasts.h"

#include <algorithm>
#include <cmath>

namespace theia {
namespace {

constexpr double kRise = 2.2;     // a blast is that much more than what was left of the one before
constexpr double kFaintest = 0.01;  // of a usual impact
constexpr double kFading = 0.7;   // below that share of its peak a blast is over, and what rises again is the next
constexpr double kForget = 0.4;   // code time

}  // namespace

void BlastWatch::reset() { *this = {}; }

void BlastWatch::goBack(double time, double power, std::vector<Blast>& blasts) {
    std::erase_if(blasts, [&](const Blast& b) { return b.time >= time; });
    time_ = time;
    least_ = power;
    rising_ = false;
    if (blasts.empty()) return;
    Blast& b = blasts.back();
    if (b.peak > time) {  // on its way up, and how far it goes is open again
        b.power = std::min(b.power, power);
        b.peak = time;
    }
    rising_ = power > kFading * b.power;
}

bool BlastWatch::feed(double time, double power, const Vec3f& center, double scale, std::vector<Blast>& blasts) {
    const double dt = std::max(time - time_, 0.0);
    time_ = time;
    if (rising_ && !blasts.empty()) {
        Blast& b = blasts.back();
        if (power > b.power) {
            b.power = power;
            b.peak = time;
        }
        if (power < kFading * b.power) {
            rising_ = false;
            least_ = power;
        }
        return false;
    }
    least_ = std::min(power, least_ + (power - least_) * (1.0 - std::exp(-dt / kForget)));
    if (power < kRise * least_ + kFaintest * scale) return false;
    rising_ = true;
    blasts.push_back({time - dt, power, center, time});
    return true;
}

}  // namespace theia

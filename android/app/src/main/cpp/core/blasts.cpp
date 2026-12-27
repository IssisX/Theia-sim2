#include "core/blasts.h"

#include <algorithm>
#include <cmath>

namespace theia {
namespace {

constexpr double kRise = 2.2;     // a blast is that much more than what was left of the one before
constexpr double kFaintest = 0.01;  // of a usual impact
constexpr double kForget = 0.4;   // code time

}  // namespace

void BlastWatch::reset(double time, double power) {
    time_ = time;
    least_ = power;
    rising_ = false;
}

bool BlastWatch::feed(double time, double power, const Vec3f& center, double scale, std::vector<Blast>& blasts) {
    const double dt = std::max(time - time_, 0.0);
    time_ = time;
    if (rising_ && !blasts.empty()) {
        Blast& b = blasts.back();
        b.power = std::max(b.power, power);
        if (power < 0.7 * b.power) {
            rising_ = false;
            least_ = power;
        }
        return false;
    }
    least_ = std::min(power, least_ + (power - least_) * (1.0 - std::exp(-dt / kForget)));
    if (power < kRise * least_ + kFaintest * scale) return false;
    rising_ = true;
    blasts.push_back({time - dt, power, center});
    return true;
}

}  // namespace theia

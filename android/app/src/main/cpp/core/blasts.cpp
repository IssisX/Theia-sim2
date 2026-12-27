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

BlastWatch::Mark BlastWatch::mark(const std::vector<Blast>& blasts) const {
    Mark m = now_;
    m.count = uint32_t(blasts.size());
    if (m.count) m.last = blasts.back();
    return m;
}

void BlastWatch::goBack(const Mark& to, std::vector<Blast>& blasts) {
    now_ = to;
    blasts.resize(std::min<size_t>(to.count, blasts.size()));
    if (!blasts.empty()) blasts.back() = to.last;
}

BlastWatch::Mark BlastWatch::guess(double time, double power, const std::vector<Blast>& blasts) {
    Mark m;
    m.time = time;
    m.least = power;
    m.count = uint32_t(std::count_if(blasts.begin(), blasts.end(), [&](const Blast& b) { return b.time < time; }));
    if (!m.count) return m;
    m.last = blasts[m.count - 1];
    if (m.last.peak > time) {  // on its way up, and how far it had come is taken to be this far
        m.last.power = std::min(m.last.power, power);
        m.last.peak = time;
    }
    m.rising = power > kFading * m.last.power;
    return m;
}

bool BlastWatch::feed(double time, double power, const Vec3f& center, double scale, std::vector<Blast>& blasts) {
    const double dt = std::max(time - now_.time, 0.0);
    now_.time = time;
    if (now_.rising && !blasts.empty()) {
        Blast& b = blasts.back();
        if (power > b.power) {
            b.power = power;
            b.peak = time;
        }
        if (power < kFading * b.power) {
            now_.rising = false;
            now_.least = power;
        }
        return false;
    }
    now_.least = std::min(power, now_.least + (power - now_.least) * (1.0 - std::exp(-dt / kForget)));
    if (power < kRise * now_.least + kFaintest * scale) return false;
    now_.rising = true;
    blasts.push_back({time - dt, power, center, time});
    return true;
}

}  // namespace theia

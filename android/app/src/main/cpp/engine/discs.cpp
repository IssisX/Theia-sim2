#include "engine/discs.h"

#include <algorithm>
#include <cmath>

#include "core/units.h"

namespace theia {
namespace {

constexpr double kStarving = 1e-6;               // code mass per time that has to come to light for a disc to glow, and
constexpr double kDecades = 5;                   // from that on how many times ten as much for all of its glow
constexpr double kFades = units::fromHours(0.3);  // for holes of up to 100,000 Suns. Heavier ones take longer
constexpr double kLights = 1 / units::fromHours(0.13);  // no disc lights up faster than that, and it gets there gently:
constexpr double kGently = kLights / units::fromHours(0.13);  // when in between two moments matter came in, nobody knows
constexpr double kSpreads = units::fromHours(0.45);  // a disc needs that long to get to its full size
constexpr double kInner = 3.0, kEnd = 14.0;      // that, in horizons, and from where on: nearer than that matter falls in
constexpr double kShreds = 1.38;                 // how much farther out than its glow its last shreds are
// Light goes down as (1 + t / fades)^(-5/3). These three that go down evenly are never further from that than a tenth.
constexpr double kShare[] = {0.797, 0.1315, 0.0106}, kLasts[] = {0.782, 4.2, 25.0}, kAll = 1.44;

bool isThere(const gpu::Hole& h) { return h.mass + h.swallowed > 0; }
bool isHole(const gpu::Hole& h) { return isThere(h) && h.horizon > 0; }

// How far out what goes around hole `k` is its own and not another hole's (Eggleton 1983), between two moments.
double room(const gpu::SimState& a, const gpu::SimState& b, size_t k, double t) {
    const auto at = [&](size_t i) {
        const gpu::Hole &x = a.hole[i], &y = b.hole[i];
        return lerp(Vec3d{x.x, x.y, x.z}, Vec3d{y.x, y.y, y.z}, t);
    };
    double end = kEnd;
    for (size_t o = 0; o < MAX_POINTS; ++o) {
        if (o == k || !isHole(a.hole[o]) || !isHole(b.hole[o])) continue;
        const double q = std::cbrt(double(b.hole[k].horizon / b.hole[o].horizon)), lobe = 0.49 * q * q / (0.6 * q * q + std::log(1 + q));
        end = std::min(end, kShreds * lobe * length(at(o) - at(k)) / b.hole[k].horizon);
    }
    return end;
}

}  // namespace

// Lets the discs go on from moment `a`, `t` of the way to moment `b`, which comes `span` later.
void Discs::goOn(Holes& holes, const gpu::SimState& a, const gpu::SimState& b, double t, double span) {
    const Holes were = holes;
    span = std::max(span, 1e-6);
    const double dt = t * span;
    for (size_t k = 0; k < MAX_POINTS; ++k) {
        const gpu::Hole &x = a.hole[k], &y = b.hole[k];
        if (!isHole(y)) {
            holes[k] = {};
            continue;
        }
        Fed& f = holes[k];
        double gained = double(y.swallowed) - x.swallowed;
        // Only other holes and planets add to what it began with. What those had taken in goes on in its disc.
        double more = double(y.mass) - x.mass;
        for (size_t o = 0; o < MAX_POINTS && more > 1e-4 * y.mass; ++o) {
            const gpu::Hole& other = a.hole[o];
            if (o == k || !isThere(other) || isThere(b.hole[o]) || other.mass > 1.001 * more) continue;
            more -= other.mass;
            gained += other.horizon > 0 ? -other.swallowed : other.mass;
            for (size_t i = 0; i < 3; ++i) f.light[i] += were[o].light[i];
            f.glow = std::max(f.glow, were[o].glow);
        }
        if (gained <= 0 && f.light[2] <= 0) continue;
        const double fades = kFades * std::sqrt(std::max((double(y.mass) + y.swallowed) / (1e5 * units::kSunMass), 1.0));
        double all = 0;
        for (size_t i = 0; i < 3; ++i) {
            const double s = dt / (kLasts[i] * fades), left = 1 / (1 + s + 0.5 * s * s);
            f.light[i] = f.light[i] * left + std::max(gained, 0.0) / span * (kShare[i] * kLasts[i] / kAll) * (1 - left);
            all += f.light[i];
        }
        const double goal = std::clamp(std::log10(std::max(all, 1e-12) / kStarving) / kDecades, 0.0, 1.0);
        const double faster = std::min(f.faster + kGently * dt, kLights), risen = f.glow + 0.5 * (f.faster + faster) * dt;
        f.faster = goal > risen ? faster : 0;
        f.glow = std::min(goal, risen);
        f.end = f.glow > 0 ? std::min(room(a, b, k, t), std::max(f.end, kInner) + dt * (kEnd - kInner) / kSpreads) : 0.0;
    }
}

std::array<Disc, MAX_POINTS> Discs::at(const Recorder& recorder, const gpu::SimState* live, double time) {
    std::array<Disc, MAX_POINTS> out;
    if (recorder.empty()) return out;
    // Moments are dropped here and there, but never put in between: where one is still in its place, so are all before it.
    const size_t i = recorder.indexAt(time);
    size_t known = std::min(kept_.size(), i + 1);
    while (known > 0 && kept_[known - 1].serial != recorder[known - 1].serial) --known;
    if (known < i + 1) kept_.resize(known);
    for (size_t k = known; k <= i; ++k) {
        Holes h = k ? kept_[k - 1].holes : Holes{};
        if (k) goOn(h, recorder[k - 1].state, recorder[k].state, 1, recorder[k].time - recorder[k - 1].time);
        kept_.push_back({recorder[k].serial, h});
    }
    Holes holes = kept_[i].holes;
    // From there on what the next moment tells, or the solver.
    const Snapshot& a = recorder[i];
    const bool last = i + 1 == recorder.size();
    const gpu::SimState& b = !last ? recorder[i + 1].state : live ? *live : a.state;
    const double span = (last && live ? double(live->timeHi) + live->timeLo : last ? time : recorder[i + 1].time) - a.time;
    double t = span > 0 ? std::clamp((time - a.time) / span, 0.0, 1.0) : 0.0;
    if (t > 0) goOn(holes, a.state, b, t, span);
    for (size_t k = 0; k < MAX_POINTS; ++k) {
        const gpu::Hole &x = a.state.hole[k], &y = b.hole[k];
        const Vec3f spin = lerp(Vec3f{x.spinX, x.spinY, x.spinZ}, Vec3f{y.spinX, y.spinY, y.spinZ}, float(t));
        out[k] = {float(holes[k].glow), float(holes[k].end), length(spin) > 0 ? normalize(spin) : Vec3f{0, 0, 1}};
    }
    return out;
}

}  // namespace theia

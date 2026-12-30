#include "engine/governor.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace theia {
namespace {

constexpr double kGpuUtilization = 0.95;  // of the time, where nobody waits for more
constexpr double kDotsPerPicture = 2;     // a movement this small from one picture to the next looks even
constexpr double kStaysCalm = 1.7;        // times that before it needs more of them again: physics with more time is up to half as fast again
constexpr double kFewerAfter = 1;         // seconds
constexpr double kFewest = 15;            // pictures per second, however slow things are
constexpr double kSettles = 2;            // seconds until what moves is believed to have become slow
constexpr double kRoom = 1.1;             // times what more pictures need has to be there before they come
constexpr double kLongest = 150;          // milliseconds for a picture with every dot where one follows another: a finger may have to wait for it
constexpr float kRates[] = {60, 40, 30, 20, 15, 12, 10, 7.5f, 6, 5};  // pictures per second that suit displays of 60 and 120 Hz

// Android slows the chips by itself long before the phone gets too hot, so the app gives way only
// once it reports severe heat, and then little by little. Below that it comes back, slowly, so a long
// run settles around the pace the phone can keep up instead of swinging. Half of the GPU's time does
// it: a Galaxy Z Fold 6 cooled down from severe heat with its GPU busy for 70 %. The forecast
// (thermal headroom) stays out of it: a cool one reported a hot one.
float cooledDuty(float duty, int status, double dt) {
    const float t = float(dt);
    if (status >= kThermalCritical) return std::max(duty - 0.20f * t, std::min(duty, 0.25f));
    if (status >= kThermalSevere) return std::max(duty - 0.02f * t, std::min(duty, 0.50f));
    if (status >= kThermalModerate) return std::min(duty + 0.004f * t, 1.0f);
    return std::min(duty + 0.02f * t, 1.0f);
}

}  // namespace

const Governor::Plan& Governor::update(const Input& in) {
    // Physics gets the GPU while it runs, so the display settles at 60 Hz; everything else may
    // use the panel's full rate when drawing is cheap enough.
    float fps = 60;
    if (!in.simulating && in.displayHz > 90 && in.drawMs < 1000.0 / in.displayHz * 0.8) fps = in.displayHz;
    if (in.thermalStatus >= kThermalSevere) fps = 40;
    if (in.thermalStatus >= kThermalCritical) fps = 30;
    plan_.duty = cooledDuty(plan_.duty, in.thermalStatus, in.dt);
    plan_.halt = in.thermalStatus >= kThermalEmergency;

    // A picture at rest has the time to get every dot. While gas boils one follows another, and half of the time has to do for them: a run
    // is to start on a cool phone. From one of 20 a second to the next hardly a dot changes by more than two steps of 255. A GPU with so
    // little to do slows down, up to four times: then they are fewer, not coarser. What is to come once things move stays as it is.
    plan_.dozes = in.rests && in.boils;
    slow_ = plan_.dozes && (slow_ || (plan_.still && !in.every && in.stillMs > 2 * kLongest));
    plan_.still = in.rests && (!in.boils || in.every || (!slow_ && in.stillMs > 0 && (plan_.still || in.stillMs < kLongest)));
    if (plan_.dozes) {
        const double ms = std::max(plan_.still ? in.stillMs : in.drawMs, 1.0);
        plan_.targetFps = plan_.displayFps = float(std::clamp(500.0 * in.share * plan_.duty / ms, 0.2, 20.0));
        return plan_;
    }

    // Heat comes from pictures and physics alike, so what it leaves of the GPU's time is for both.
    plan_.full = in.simulating && in.behind && !in.hand && !plan_.halt && in.share >= 1 && plan_.duty >= 1;
    const double part = plan_.full ? 1.0 : kGpuUtilization * in.share * plan_.duty;
    if (in.hand) {
        rate_ = fps;
        fewer_ = 0;
    } else {
        // Pictures never take more than their own share: all of it without physics, three quarters beside it, two thirds where
        // physics lags behind. Then it also gets the time of pictures that would show next to nothing new, and half of the share.
        const float enough = in.thermalStatus >= kThermalSevere ? 20 : 30;
        const bool lags = in.simulating && in.behind;
        calm_ = lags && in.stir < kDotsPerPicture * enough * (calm_ ? kStaysCalm : 1);
        const float most = calm_ ? std::min(fps, enough) : fps;
        const double fit = in.drawMs > 0 ? 1000.0 * part * (!in.simulating ? 1.0 : calm_ ? 0.5 : lags ? 2.0 / 3.0 : 0.75) / in.drawMs : 1e9;
        const auto fits = [&](float r) { return r <= most && r <= (r > rate_ ? fit / kRoom : fit); };
        float rate = kRates[std::size(kRates) - 1];
        if (fits(fps)) {
            rate = fps;
        } else {
            for (float r : kRates)
                if (fits(r)) {
                    rate = r;
                    break;
                }
        }
        fewer_ = rate < rate_ ? fewer_ + in.dt : 0;
        if (rate > rate_ || fewer_ > kFewerAfter) {
            rate_ = rate;
            fewer_ = 0;
        }
        fps = std::min(fps, rate_);
    }
    // 40 pictures on a display that shows 60 would stay for one refresh and for two in turn. So every second refresh gets one, until
    // the display has followed: some never do.
    plan_.targetFps = plan_.displayFps = std::min(fps, in.displayHz);
    if (const float each = in.refreshHz / plan_.displayFps; each > 1.05f && each < 1.95f) plan_.targetFps = in.refreshHz / 2;

    const double frameMs = 1000.0 / plan_.targetFps;
    const double both = frameMs * part;
    // Under a finger pictures may take more than that, for as long as it is there. Physics does not stop for them.
    plan_.solverMs = plan_.halt ? 0.0 : std::max(both - in.drawMs, std::max(both * 0.25, in.drawMs / 3.0 * plan_.duty));

    // Pictures get every dot, and physics gives way to them, as long as 30 of them a second fit into two thirds of the time.
    // Only where they would stutter are they coarser. What hardly moves needs fewer, so slow motion stays sharp whatever it costs.
    const double needs = std::clamp(in.stir / kDotsPerPicture, kFewest, 30.0);
    need_ = in.simulating ? std::max(needs, need_ + (needs - need_) * std::min(in.dt / kSettles, 1.0)) : 30;
    const double longest = 1000.0 / (need_ * kRoom) * part * (in.simulating ? 2.0 / 3.0 : 1.0);
    const int finest = int(std::size(kScales)) - 1, coarsest = in.every ? finest : in.stars ? kSoft : in.glow > 0 ? 0 : kSharp;
    const auto cost = [&](int s) { return 1.0 - in.drawShare * (1.0 - double(kScales[s]) * kScales[s]); };  // of one with every dot
    const auto fits = [&](int s, double ms) { return ms * cost(s) / cost(scale_) < longest * 0.8; };
    sinceChange_ += in.dt;
    sinceFiner_ += in.dt;
    if (sinceFiner_ > 2 * wait_) wait_ = kWait;
    heavy_ = in.drawMs > longest ? heavy_ + in.dt : 0;
    const bool light = scale_ < finest && in.drawMs > 0 && fits(scale_ + 1, in.drawMs);
    most_ = light ? std::max(light_ > 0 ? most_ : 0, in.drawMs) : 0;
    light_ = light ? light_ + in.dt : 0;
    if (scale_ < coarsest) {
        scale_ = coarsest;
        heavy_ = light_ = sinceChange_ = 0;
    } else if (heavy_ > 0.4 && scale_ > coarsest && sinceChange_ > 0.8) {
        // One that swings back and forth is worse than one that stays a little coarse.
        if (std::exchange(grown_, false) && sinceFiner_ < 2 * wait_) wait_ = std::min(2 * wait_, kWaitMost);
        --scale_;
        heavy_ = light_ = sinceChange_ = 0;
    } else if (light_ > 2.5 && sinceChange_ > (fits(finest, 1.5 * most_) ? kWait : wait_)) {
        // All the way back at once: a picture that gets sharper in steps shows each of them.
        int next = scale_ + 1;
        while (next < finest && fits(next + 1, most_)) ++next;
        scale_ = next;
        heavy_ = light_ = sinceChange_ = sinceFiner_ = 0;
        grown_ = true;
    }
    plan_.glowScale = kScales[scale_];
    plan_.renderScale = kScales[!in.stars && in.glow < 1 ? std::max(scale_, kSharp) : scale_];
    return plan_;
}

}  // namespace theia

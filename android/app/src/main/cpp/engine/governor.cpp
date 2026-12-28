#include "engine/governor.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace theia {
namespace {

constexpr double kGpuUtilization = 0.95;  // leave the compositor some time every frame

// Android slows the chips by itself long before the phone gets too hot, so physics gives way only
// once it reports severe heat, and then little by little. In between it holds what it has, so a long
// run settles at the pace the phone can keep up instead of swinging. The forecast (thermal headroom)
// stays out of it: a cool Galaxy Z Fold 6 reported a hot one.
float cooledDuty(float duty, int status, double dt) {
    const float t = float(dt);
    if (status >= kThermalCritical) return std::max(duty - 0.20f * t, std::min(duty, 0.15f));
    if (status >= kThermalSevere) return std::max(duty - 0.02f * t, std::min(duty, 0.30f));
    if (status >= kThermalModerate) return duty;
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
    plan_.targetFps = std::min(fps, in.displayHz);

    plan_.duty = cooledDuty(plan_.duty, in.thermalStatus, in.dt);
    plan_.halt = in.thermalStatus >= kThermalEmergency;

    const double frameMs = 1000.0 / plan_.targetFps;
    const double available = frameMs * kGpuUtilization * in.share - in.drawMs;
    // Physics keeps a quarter of the frame, also when drawing alone takes longer than planned.
    const double quarter = std::max(frameMs * 0.25, in.drawMs / 3.0);
    plan_.solverMs = plan_.halt ? 0.0 : std::max(available, quarter) * plan_.duty;

    // Resolution follows the drawing cost, one notch at a time and never flapping.
    const double allowed = frameMs * (in.simulating ? 0.30 : 0.70);
    sinceChange_ += in.dt;
    const int coarsest = in.glow > 0 ? 0 : kSharp;
    const bool canGrow = scale_ + 1 < int(std::size(kScales));
    const double grown = canGrow ? in.drawMs * (1.0 + in.drawShare * (std::pow(kScales[scale_ + 1] / kScales[scale_], 2) - 1.0)) : 0;
    heavy_ = in.drawMs > allowed ? heavy_ + in.dt : 0;
    light_ = canGrow && in.drawMs > 0 && grown < allowed * 0.8 ? light_ + in.dt : 0;
    if (scale_ < coarsest) {
        scale_ = coarsest;
        heavy_ = light_ = sinceChange_ = 0;
    } else if (heavy_ > 0.4 && scale_ > coarsest && sinceChange_ > 0.8) {
        --scale_;
        heavy_ = light_ = sinceChange_ = 0;
    } else if (light_ > 2.5 && sinceChange_ > 4.0) {
        ++scale_;
        heavy_ = light_ = sinceChange_ = 0;
    }
    plan_.glowScale = kScales[scale_];
    plan_.renderScale = in.glow < 1 ? kScales[std::max(scale_, kSharp)] : plan_.glowScale;
    return plan_;
}

}  // namespace theia

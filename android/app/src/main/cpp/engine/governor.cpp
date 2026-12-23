#include "engine/governor.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace theia {
namespace {

constexpr double kGpuUtilization = 0.95;  // leave the compositor some time every frame

float dutyFor(int status, float headroom) {
    switch (status) {
        case kThermalNone:
        case kThermalLight:
            // Back off a little just before the system has to throttle.
            return headroom > 0.90f ? std::clamp(1.0f - (headroom - 0.90f) * 2.5f, 0.6f, 1.0f) : 1.0f;
        case kThermalModerate: return 0.60f;
        case kThermalSevere: return 0.35f;
        case kThermalCritical: return 0.15f;
        default: return 0.0f;
    }
}

}  // namespace

const Governor::Plan& Governor::update(const Input& in) {
    // Physics gets the GPU while it runs, so the display settles at 60 Hz; everything else may
    // use the panel's full rate when drawing is cheap enough.
    float fps = 60;
    if (!in.simulating && in.displayHz > 90 && in.drawMs < 1000.0 / in.displayHz * 0.8) fps = in.displayHz;
    if (in.thermalStatus >= kThermalModerate) fps = 60;
    if (in.thermalStatus >= kThermalSevere) fps = 40;
    if (in.thermalStatus >= kThermalCritical) fps = 30;
    plan_.targetFps = std::min(fps, in.displayHz);

    // Cool down quickly, recover slowly.
    const float duty = dutyFor(in.thermalStatus, in.thermalHeadroom);
    const double rate = duty < plan_.duty ? 1.0 : 0.1;
    plan_.duty += (duty - plan_.duty) * float(1.0 - std::exp(-in.dt * rate));
    plan_.halt = in.thermalStatus >= kThermalEmergency;

    const double frameMs = 1000.0 / plan_.targetFps;
    const double available = frameMs * kGpuUtilization - in.drawMs;
    // Physics keeps a quarter of the frame, also when drawing alone takes longer than planned.
    const double quarter = std::max(frameMs * 0.25, in.drawMs / 3.0);
    plan_.solverMs = plan_.halt ? 0.0 : std::max(available, quarter) * plan_.duty;

    // Resolution follows the drawing cost, one notch at a time and never flapping.
    const double allowed = frameMs * (in.simulating ? 0.30 : 0.70);
    sinceChange_ += in.dt;
    const bool canGrow = scale_ + 1 < int(std::size(kScales));
    const double grown = canGrow ? in.drawMs * (1.0 + in.drawShare * (std::pow(kScales[scale_ + 1] / kScales[scale_], 2) - 1.0)) : 0;
    heavy_ = in.drawMs > allowed ? heavy_ + in.dt : 0;
    light_ = canGrow && in.drawMs > 0 && grown < allowed * 0.8 ? light_ + in.dt : 0;
    if (heavy_ > 0.4 && scale_ > 0 && sinceChange_ > 0.8) {
        --scale_;
        heavy_ = light_ = sinceChange_ = 0;
    } else if (light_ > 2.5 && sinceChange_ > 4.0) {
        ++scale_;
        heavy_ = light_ = sinceChange_ = 0;
    }
    plan_.renderScale = kScales[scale_];
    return plan_;
}

}  // namespace theia

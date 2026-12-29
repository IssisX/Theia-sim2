// Color tables. The shaders, the native labels and the Compose legends all read these.
#pragma once
#include <array>

#include "shared/render_types.h"

namespace theia {

struct Palette {
    std::array<Vec4f, RAMP_COUNT * RAMP_SAMPLES> ramps;  // linear sRGB, w = intensity
    std::array<Vec4f, 4> material;                       // rock and iron of the first two bodies, linear
    std::array<Vec4f, FITS - 4> others;                  // and of all others in a scene
    std::array<Vec4f, 5> phase;                          // indexed by PHASE_*, linear
};
const Palette& palette();
Vec4f gasColor(double kelvin);  // of a star's gas, w: how brightly it glows

constexpr uint32_t kGasLegend = VIEW_PHASE + 1;  // in place of a view: how hot the gas of a star is

// Tone-mapped sRGB (0xAARRGGBB) of a ramp position, for user-interface legends. Of materials, the first four stand from 0 to 1
// and those of the other bodies of a scene behind them.
uint32_t legendColor(uint32_t viewMode, float position, bool iron);

float srgbToLinear(float c);
float linearToSrgb(float c);

}  // namespace theia

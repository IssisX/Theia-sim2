// Color tables. The shaders, the native labels and the Compose legends all read these.
#pragma once
#include <array>

#include "shared/render_types.h"

namespace theia {

struct Palette {
    std::array<Vec4f, RAMP_COUNT * RAMP_SAMPLES> ramps;  // linear sRGB, w = intensity
    std::array<Vec4f, 4> material;                       // indexed by MaterialId, linear
    std::array<Vec4f, 5> phase;                          // indexed by PHASE_*, linear
};
const Palette& palette();

// Tone-mapped sRGB (0xAARRGGBB) of a ramp position, for user-interface legends.
uint32_t legendColor(uint32_t viewMode, float position, bool iron);

float srgbToLinear(float c);
float linearToSrgb(float c);

}  // namespace theia

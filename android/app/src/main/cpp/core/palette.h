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
    std::array<Vec4f, 5> starlight;                      // of a galaxy, indexed by LIGHT_OF_*, linear and as bright as each other
    std::array<Vec4f, 16> galaxies;                      // what is made of what, by a particle's material, see shared/galaxy.h
};
const Palette& palette();
Vec4f gasColor(double kelvin);  // of a star's gas, w: how brightly it glows

// In place of a view: how hot the gas of a star is, the light of the stars of a galaxy, and what galaxies are made of.
constexpr uint32_t kGasLegend = VIEW_PHASE + 1, kStarlightLegend = VIEW_PHASE + 2, kGalaxyLegend = VIEW_PHASE + 3;

// Tone-mapped sRGB (0xAARRGGBB) of a ramp position, for user-interface legends. Of materials, the first four stand from 0 to 1
// and those of the other bodies of a scene behind them. Of starlight and of galaxies, the position is the number of the color.
uint32_t legendColor(uint32_t viewMode, float position, bool iron);

float srgbToLinear(float c);
float linearToSrgb(float c);

}  // namespace theia

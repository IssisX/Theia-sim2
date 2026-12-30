#include "engine/galaxy_look.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <limits>

#include "core/palette.h"
#include "shared/galaxy.h"

namespace theia {
namespace {

constexpr double kStarsShown = 5e5;    // where something as long as the unit is `kWidth` dots long, and more by the square of that
constexpr double kWidth = 160;
constexpr double kMostStars = 1.2e6;   // that the GPU of a phone can draw in time
constexpr double kStarsEach = 12;      // and for each particle, as each has to be looked at anyway
constexpr float kBright = 0.3f;        // light of an average star, where one makes a dot white in the middle of it
constexpr float kSharp = 0.75f;        // dots of a usual phone, see `starlight.y`
constexpr float kSharpest = 0.6f;      // a star that lies between two dots would look dimmer than others

Vec4f linear(uint32_t hex) {
    return {srgbToLinear(float(hex >> 16 & 255) / 255), srgbToLinear(float(hex >> 8 & 255) / 255), srgbToLinear(float(hex & 255) / 255), 1};
}

}  // namespace

void lookAtGalaxies(gpu::FrameUniforms& u, const GalaxyLook& look) {
    const Staging& s = look.staging;
    const GalaxySplit& split = s.split;
    u.mode.x = u.mode.x == VIEW_PHASE ? VIEW_THERMAL : u.mode.x;  // nothing there melts or boils
    u.mode.y |= LOOK_GALAXIES;
    u.gas.z = float(look.topSpeed);
    u.space.x = u.mode.x == VIEW_THERMAL ? 1.0f : 0.35f;
    // Dust is laid out from the middle of its galaxy. Once that has become part of another one, any place in there will do.
    for (size_t k = 0; k < std::min(s.bodies.size(), std::size(u.galaxy)); ++k) {
        const SceneBody* is = look.scene.find(s.bodies[k].id);
        const Vec3f at = is ? is->pos : look.scene.bodies.empty() ? Vec3f{} : look.scene.bodies.front().pos;
        u.galaxy[k] = {at.x, at.y, at.z, is ? is->radius : 0.0f};
    }
    const double stars = split.mass[1] * double(split.starsEnd - split.gas);
    u.starlight = {float(kStarsShown / (kWidth * kWidth) / std::max(stars, 1e-9)), std::max(kSharp * look.pxPerDp / 2.625f, kSharpest),
                   u.mode.x == VIEW_THERMAL ? 1.0f : 0.0f, look.pointMost};
    const double most = std::min(kMostStars, kStarsEach * double(u.mode.z));
    u.sorts = {split.gas, split.starsEnd, uint32_t(most), look.dustHeight};
    u.sortMass = {float(split.mass[0]), float(split.mass[1]), float(split.mass[2]), kBright};
    if (const char* t = getenv("TUNE")) { float a = 1, b = kBright, c = u.starlight.y, d = u.starlight.z; sscanf(t, "%f,%f,%f,%f", &a, &b, &c, &d); u.starlight.x *= a; u.sortMass.w = b; u.starlight.y = c; u.starlight.z *= d; }  // TUNE
    // By galaxy: its gas, the stars of its disc, those of its bulge, its dark matter.
    constexpr uint32_t kColors[4][4] = {{0x7FE0F2, 0x3F8CFF, 0x9DB4FF, 0x2B2550},
                                        {0xFFD36B, 0xFF7A2F, 0xFFB08A, 0x40202E},
                                        {0xB8F08A, 0x49B35A, 0xCFEBB0, 0x1D3626},
                                        {0xF7B4E8, 0xD658B8, 0xF2C6E6, 0x3A1C36}};
    for (size_t which = 0; which < 4; ++which)
        for (size_t part = 0; part < 4; ++part) u.materialColor[which << GALAXY_WHICH | part] = linear(kColors[which][part]);
}

}  // namespace theia

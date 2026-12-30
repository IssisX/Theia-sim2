#include "engine/galaxy_look.h"

#include <algorithm>

#include "core/palette.h"

namespace theia {
namespace {

constexpr double kStarsShown = 3.5e5;  // where something as long as the unit is `kWidth` dots long, and more by the square of that
constexpr double kWidth = 160;
constexpr double kMostStars = 1.2e6;   // that the GPU of a phone can draw in time
constexpr double kStarsEach = 12;      // and for each particle, as each has to be looked at anyway
constexpr float kBright = 0.21f;       // light of an average star, where one makes a dot white in the middle of it
constexpr float kSharp = 0.75f;        // dots of a usual phone, see `starlight.y`
constexpr float kSharpest = 0.6f;      // a star that lies between two dots would look dimmer than others
constexpr float kDust = 1.5f;          // how much darker than it is, so that its lanes show in a galaxy that is seen from above

}  // namespace

void lookAtGalaxies(gpu::FrameUniforms& u, const GalaxyLook& look) {
    const Staging& s = look.staging;
    const GalaxySplit& split = s.split;
    u.mode.x = u.mode.x == VIEW_PHASE ? VIEW_THERMAL : u.mode.x;  // nothing there melts or boils
    u.mode.y |= LOOK_GALAXIES;
    u.gas.z = float(look.topSpeed);
    u.quality.z = look.softness;
    u.ground = {look.up.x, look.up.y, look.up.z, look.night};
    u.groundLook = {look.ahead.x, look.ahead.y, look.ahead.z, look.skylight};
    u.sunUp = {look.earth.x, look.earth.y, look.earth.z, float(s.sun.particle)};
    u.space.x = u.mode.x == VIEW_THERMAL ? 1.0f : 0.35f;
    // Dust is laid out from the middle of its galaxy. Once that has become part of another one, any place in there will do.
    for (size_t k = 0; k < std::min(s.bodies.size(), std::size(u.galaxy)); ++k) {
        const SceneBody* is = look.scene.find(s.bodies[k].id);
        const Vec3f at = is ? is->pos : look.scene.bodies.empty() ? Vec3f{} : look.scene.bodies.front().pos;
        u.galaxy[k] = {at.x, at.y, at.z, is ? is->radius : 0.0f};
    }
    const double stars = split.mass[1] * double(split.starsEnd - split.gas);
    u.starlight = {float(kStarsShown / (kWidth * kWidth) / std::max(stars, 1e-9)), std::max(kSharp * look.pxPerDp / 2.625f, kSharpest),
                   u.mode.x == VIEW_THERMAL ? kDust : 0.0f, look.pointMost};
    const double most = std::min(kMostStars, kStarsEach * double(u.mode.z));
    u.sorts = {split.gas, split.starsEnd, uint32_t(most), look.dustHeight};
    u.sortMass = {float(split.mass[0]), float(split.mass[1]), float(split.mass[2]), kBright};
    std::copy(palette().galaxies.begin(), palette().galaxies.end(), u.materialColor);
    std::copy(palette().starlight.begin(), palette().starlight.end(), u.phaseColor);
}

}  // namespace theia

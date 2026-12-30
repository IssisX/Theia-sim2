// Galaxies: a disc of stars and gas that turns around a bulge of old stars, all of it inside a far larger cloud of dark matter.
// Every particle is on its way from the first step on, at a speed that keeps its galaxy the way it is.
// Everything in the units of galaxies, see units::kGalaxies.
#pragma once
#include <array>
#include <span>
#include <vector>

#include "core/planet.h"

namespace theia {

struct GalaxyModel {
    // The length of a disc: with each of them there is e times less of it. That of a ball: a quarter of it is inside.
    struct Part { double mass = 0, length = 0; };
    Part gas, disc, bulge, dark;
    double height = 0;  // of the disc of stars. That of the gas is a third of it
    int arms = 2;       // it begins with so many, wound up by the angle. From then on they come and go by themselves
    double pitch = 0;
    double mass() const { return gas.mass + disc.mass + bulge.mass + dark.mass; }
    double reach() const { return 5 * disc.length; }  // about as far as one sees stars
};
GalaxyModel milkyWay();
GalaxyModel andromeda();

// The one of the two whose mass is nearer, as a whole so much heavier or lighter.
GalaxyModel galaxyOf(double mass);
bool isAndromeda(double mass);

// Where a galaxy is, and how its disc lies there.
struct GalaxyPlace {
    Vec3d pos, vel;
    double lean = 0, toward = 0;  // its axis leans from z by that, then turns about z
    Vec3d turned(const Vec3d& v) const;  // from its own axes
};
// The two angles as one number. It goes through a float on its way to the app and back, which holds 24 bits. 0: flat in the plane.
uint32_t liesAs(double lean, double toward);
double leanOf(uint32_t lies);
double towardOf(uint32_t lies);

// Gravity is softened over that.
constexpr double kGalaxySoftness = 0.012, kDarkSoftness = 0.15;

// Their particles come in three sorts, one behind the other, as the solver takes them, see shared/galaxy.h: gas, stars, dark matter.
struct GalaxySplit {
    uint32_t gas = 0, starsEnd = 0;  // where the first two end
    std::array<double, 3> mass{};    // of one particle of each sort
};
struct GalaxyParticles {
    std::vector<ParticleInit> all;
    GalaxySplit split;
};
// Each around the origin, at rest and with its disc in the plane.
GalaxyParticles makeGalaxies(std::span<const GalaxyModel> models, uint32_t count, uint64_t seed);
// The one star among these that lies in the first of the galaxies as ours does in the Milky Way: 26,000 light-years from its middle, on
// the side where the other one comes by.
uint32_t sunAmong(std::span<const ParticleInit> made, const GalaxyModel& home);
// Moves them to their places.
void put(std::span<ParticleInit> particles, std::span<const GalaxyPlace> places);

}  // namespace theia

// Differentiated planet construction: hydrostatic profile plus low-noise particle placement.
#pragma once
#include <vector>

#include "core/materials.h"
#include "core/math.h"

namespace theia {

struct ProfileSample {
    double r, m, rho, tempK, pressure;
    int material;
    double u = 0;  // of measured rock
};

struct PlanetProfile {
    std::vector<ProfileSample> samples;  // center to surface
    double mass = 0, radius = 0, coreRadius = 0, coreMass = 0, centralPressure = 0;
    bool small = false;
    bool measuredRock = false;  // shared/rock.h instead of eos.h
};

constexpr double kSurfaceDensity = 0.13;  // of rock at a planet's surface, code units
constexpr double kSmoothing = 1.25;  // smoothing length in particle spacings: ~65 neighbors
// How far apart particles are inside a planet, or a star in the units of stars. The solver softens gravity over 0.6 of it.
inline double usualSpacing(double particleMass, bool stars) { return std::cbrt(particleMass / (stars ? 1.0 : 0.22)); }
constexpr double kSoftening = 0.6;

struct ParticleInit {
    Vec3f pos;
    float u;
    uint32_t material;  // MaterialId
    float rho;          // of the profile
    // What the solver will find there once it has looked at all neighbors. The picture need not wait for that.
    float foundRho, tempK;
    uint32_t phase;
    Vec3f surface;  // see `surf` in sim_common.glsl
    Vec3f vel{};    // only of galaxies, whose particles are on their way from the start
};

// Solves dP/dr = -rho G m / r^2 for an iron core of mass fraction `coreFraction` under a silicate mantle. Planets like
// Earth are still hot from growing. Small worlds have long gone cold, and everything about them is in their own units.
PlanetProfile solveProfile(double mass, double coreFraction, bool measuredRock = false, bool small = false);

// Places exactly `count` equal-mass particles on spherical shells that follow the profile
// (after Kegerreis et al. 2019), with deterministic per-shell rotations drawn from `seed`.
std::vector<ParticleInit> placeParticles(const PlanetProfile& p, uint32_t count, bool impactor, uint64_t seed);

}  // namespace theia

// Bodies are built from shells: particles spread evenly over spheres around one center. That way the solver's sums over
// neighbors can be told beforehand, because they are the same all over a shell.
#pragma once
#include <vector>

#include "core/planet.h"

namespace theia {

struct Shell {
    int material;
    uint32_t count;
    double r, rho;
    float u;
    double foundRho = 0, surface = 0;
};

// What the solver will find: the density with the smoothing length that belongs to it, and the surface weight, the slope of
// the matter around it.
void lookAround(std::vector<Shell>& shells, double particleMass);

// Moves shells of star gas, without loss or gain of heat, to where pressure and weight are in balance in the solver, whose
// gravity is softened over `soft`.
void restShells(std::vector<Shell>& shells, double particleMass, double soft);

// Appends the particles of a shell, copies of `like` but for their place, turned at random.
void placeShell(const Shell& shell, ParticleInit like, Prng& rng, std::vector<ParticleInit>& out);

}  // namespace theia

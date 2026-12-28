// Stars: what is inside a ball of gas that carries its own weight, and particles that rest from the first step on.
// Everything in the units of stars, see units::kStarLength.
#pragma once
#include <vector>

#include "core/planet.h"

namespace theia {

// Of a star in its prime, by its mass.
double starRadius(double mass);

struct Star {
    double mass = 0, radius = 0;
    double coreMass = 0, coreRadius = 0;  // where hydrogen has burned to helium. Small stars stay mixed and have none
    double centralK = 0, centralDensity = 0;
    double surfaceDensity = 0;            // of the outermost particles
    std::vector<ParticleInit> particles;  // from the inside out, material 1 in the core
};

// The gas follows a polytrope, as Eddington's stars do: P ~ rho^(1 + 1/n), n = 3 from the Sun up, 3/2 in small stars.
// `soft`: over which length the solver softens gravity.
Star makeStar(double mass, uint32_t count, double soft, uint64_t seed);

}  // namespace theia

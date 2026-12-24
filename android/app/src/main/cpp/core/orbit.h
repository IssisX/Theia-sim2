// Two-body orbital mechanics used by the staging preview, the slingshot aim and clump tracking.
#pragma once
#include <vector>

#include "core/math.h"

namespace theia {

struct OrbitalElements {
    double semiMajor = 0;      // negative for hyperbolic orbits
    double eccentricity = 0;
    double inclinationDeg = 0; // relative to the z = 0 reference plane
    double periapsis = 0;
    double apoapsis = 0;       // infinity when unbound
    double period = 0;         // infinity when unbound
    double energy = 0;         // specific orbital energy
    bool bound = false;
};

// Osculating elements of a relative state with gravitational parameter mu.
OrbitalElements elementsFromState(const Vec3d& r, const Vec3d& v, double mu);

struct TrajectoryPrediction {
    std::vector<Vec3f> path;     // relative positions, start first
    bool hits = false;
    double contactTime = 0;
    Vec3d contactPos, contactVel;
    double impactAngleDeg = 0;   // 0 = head-on, 90 = grazing
    double impactSpeed = 0;
    double closestApproach = 0;
    OrbitalElements elements;
};

// Integrates a relative two-body orbit until contact at `contactDistance`, or for `maxTime`.
TrajectoryPrediction predictTrajectory(Vec3d r, Vec3d v, double mu, double contactDistance, double maxTime,
                                       int maxPoints);

}  // namespace theia

// Orbital mechanics used by the staging preview, the slingshot aim and clump tracking.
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

// Where one of two bodies is and how fast, as the other sees it.
struct Waypoint {
    double time = 0;
    Vec3d pos, vel;
};

// The way of two bodies through empty space from the moment `from` on, in even legs of `leg` at most. It begins at time 0 with
// r and v and ends where they first come as close as `near`, or where they are closest if that is further apart. Empty: that
// is over by then. The first point is that at `from`. Their bulges at the equator pull as well. `bulge`: of both, how much
// more it takes to turn one about its axis z than about another, over its mass.
std::vector<Waypoint> coast(Vec3d r, Vec3d v, double mu, double bulge, double near, double from, double maxTime, double leg);

constexpr double kLastOrbit = 3.0;  // horizons: nearer than that nothing goes around a black hole

// One of many bodies that all pull on each other, as if its mass were in its middle.
struct Mover {
    Vec3d pos, vel;
    double mass = 0, radius = 0;  // a black hole has no surface, only
    double horizon = 0;           // from where nothing returns. It pulls harder than Newton says where it is near
    bool minor = false;           // a planet beside stars: others do not care whether they meet it
    // A body that comes this close to a black hole is torn apart by it.
    double tornAt(const Mover& hole) const { return radius * std::cbrt(hole.mass / mass); }
};

// Lets them go their way for a while, or back. What gets into a black hole stays there.
void moveOn(std::vector<Mover>& bodies, double time);

// Two bodies that meet: they touch, or one of them goes by a black hole where it is torn or nearly so.
struct Meeting {
    int a = -1, b = -1;  // -1: nobody meets anybody
    bool touch = false;
    double time = 0, distance = 0, speed = 0;
    Vec3d at;            // the middle between them
};

struct Forecast {
    std::vector<std::vector<Vec3f>> paths;  // of each body, start first, closer points where it turns. They end where two of them touch
    std::vector<std::vector<float>> times;  // when it is at each of them
    std::vector<double> around;             // when it has gone around once and starts to lie on top of itself
    double duration = 0;
    Meeting first;                          // between two that matter, if there is one
    std::vector<Vec3f> way(size_t body, double until, double from = 0) const;
};
Forecast forecast(std::vector<Mover> bodies, double maxTime, int maxPoints);

// All pairs with a surface that come within `room` times the distance at which they touch, however fast they are, in the order
// in which they do. Those that are that close now and still come closer are the first, until they are as deep in each other.
std::vector<Meeting> touches(std::vector<Mover> bodies, double maxTime, double room);

}  // namespace theia

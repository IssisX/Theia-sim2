// Turns impact parameters into two staged bodies in the center-of-mass frame, in the unit of the parameters.
#pragma once
#include <array>
#include <vector>

#include "core/net.h"
#include "core/orbit.h"
#include "core/planet.h"
#include "core/units.h"

namespace theia {

struct ImpactParams {
    float angleDeg = 45.0f;       // impact angle at contact: 0 head-on, 90 grazing
    float velocity = 1.05f;       // contact speed in units of mutual escape speed
    float massRatio = 0.13f;      // impactor mass / total mass
    float coreFraction = 0.30f;   // iron mass fraction of both bodies
    float totalMass = 1.02f;      // M_earth, or kSmallMass
    // Turns in 24 hours before they meet: above 0 the way Theia goes around Earth, below against it. The axis always
    // stands upright on the grid plane, also when a launch by hand comes in at a slant. Straight in counts as with.
    float targetSpin = 0.0f, impactorSpin = 0.0f;
    float coolingBoost = 500.0f; // multiplier on physical radiative cooling
    uint64_t seed = 4527;
    uint32_t particleCount = 32768;
    bool custom = false;          // slingshot: impactor state given explicitly
    Vec3f customPos{};            // impactor relative to target, R_earth
    Vec3f customVel{};            // impactor relative to target, code velocity
    bool shockEngine = false;     // shock fronts half as thick, for about a fifth more work
    bool measuredRock = false;    // rock and iron melt and boil as measured, see shared/rock.h. Not in small worlds

    // Two worlds about as big as Pluto, long gone cold. Their own pull is too weak to crush rock, so its strength counts.
    bool small() const { return totalMass < 0.05f; }
    bool measured() const { return measuredRock && !small(); }
    units::Unit unit() const { return {small() ? units::kSmallLength : 1.0}; }
};
constexpr float kSmallMass = float(1.02 * units::kSmallLength * units::kSmallLength * units::kSmallLength);

constexpr float kMinAngle = 0.0f, kMaxAngle = 85.0f;
constexpr float kMinVelocity = 0.8f, kMaxVelocity = 3.0f;
constexpr float kMinMassRatio = 0.02f, kMaxMassRatio = 0.5f;
constexpr float kMinCoreFraction = 0.05f, kMaxCoreFraction = 0.7f;
constexpr float kMostSpin = 9.0f;  // a day of 2.7 hours: much faster, and a planet no longer holds together
constexpr uint32_t kMinParticles = 2048, kMaxParticles = 262144;

ImpactParams sanitized(ImpactParams p);

struct BodyState {
    double mass = 0, radius = 0, coreRadius = 0;
    Vec3d pos, vel;
    uint32_t particles = 0, coreParticles = 0;
    double spin = 0;      // radians per code time about the z axis, against the orbit below 0
    double flatness = 0;  // how much shorter the axis of the turning body is than its equator, 0 = round
    double equator() const;
    double angularMomentum = 0;  // of the turning alone, along z
};

struct Staging {
    ImpactParams params;
    BodyState target, impactor;
    double contactDistance = 0;    // between the centers when the equators touch
    double escapeSpeed = 0;        // mutual, at contact
    TrajectoryPrediction approach; // impactor relative to target
    double impactParameter = 0;    // sin(angle)
    double angularMomentum = 0;    // about the center of mass
    double velocityAtInfinity = 0; // 0 when bound
};

class ScenarioBuilder {
public:
    // Recomputes only what changed; angle and velocity edits do not rebuild the planets.
    const Staging& stage(const ImpactParams& params);
    // Particles in the center-of-mass frame at t = 0, bodies at rest (bulk velocity is applied at launch).
    void particles(std::vector<ParticleInit>& out);
    // Their crust, see crust.h, on planets that have turned so far, in radians.
    std::vector<uint8_t> crust(double targetTurned = 0, double impactorTurned = 0) const;
    // Where each particle was when its planet was built, and how hot, for planets that have turned so far. Packed as
    // shaders/world.glsl reads it, two words for each. A planet's core comes first, and both from the inside out.
    std::vector<uint32_t> homes(double targetTurned = 0, double impactorTurned = 0) const;
    // How far from Earth's center its outermost particles are.
    double top() const { return targetParticles_.empty() ? 1.0 : length(toDouble(targetParticles_.back().pos)); }
    // The temperature in rock and iron of Earth, then of Theia, without the odd values next to where rock and iron meet:
    // a + b r^2 + c r^4 in Kelvin, r = 1 at the edge of the layer.
    std::array<Vec4f, 4> homeHeat() const;
    // The nets over them, for planets that have turned so far.
    Net net(double targetTurned = 0, double impactorTurned = 0) const;
    // Another number for every other set of particles, whatever else changes about the planets.
    uint64_t placement() const { return placement_; }
    const Staging& staging() const { return staging_; }

private:
    Staging staging_;
    PlanetProfile target_, impactor_;
    std::vector<ParticleInit> targetParticles_, impactorParticles_;
    float builtRatio_ = -1, builtCore_ = -1, builtMass_ = -1;
    bool builtMeasured_ = false;
    uint64_t builtSeed_ = 0;
    uint32_t builtCount_ = 0;
    uint64_t placement_ = 0;
};

}  // namespace theia

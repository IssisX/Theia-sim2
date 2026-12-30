// Turns impact parameters into two staged bodies in the center-of-mass frame, in the unit of the parameters. Or any scene
// of planets, stars and black holes, or of galaxies.
#pragma once
#include <algorithm>
#include <array>
#include <vector>

#include "core/galaxy.h"
#include "core/net.h"
#include "core/orbit.h"
#include "core/planet.h"
#include "core/units.h"

namespace theia {

// What can stand in a scene. The order is shared with the Kotlin model.
enum class BodyType : uint8_t { Planet, Star, Hole, Galaxy };
constexpr size_t kMostBodies = 8;

struct PlacedBody {
    BodyType type = BodyType::Planet;
    float mass = 1.0f;          // of a planet in M_earth, of a star or a black hole in suns, of a galaxy in billions of suns
    float coreFraction = 0.3f;  // iron in a planet
    Vec3f pos{}, vel{};         // in the unit of the scene
    // What it does about which other one, as edits of the scene have left it, for places and speeds do not always tell that. 0: as
    // they tell it. Only core/motion knows what the number means. Of a galaxy: how its disc lies, see core/galaxy.h.
    uint32_t told = 0;
    bool sameMatter(const PlacedBody& o) const { return type == o.type && mass == o.mass && coreFraction == o.coreFraction; }
    bool operator==(const PlacedBody&) const = default;
};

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
    // A scene. Then all above that is about the two planets counts for nothing. Empty: the two planets.
    std::vector<PlacedBody> bodies;

    bool scene() const { return !bodies.empty(); }
    // Galaxies have a scene to themselves.
    bool galaxies() const { return std::any_of(bodies.begin(), bodies.end(), [](const PlacedBody& b) { return b.type == BodyType::Galaxy; }); }
    // In the units of stars, where a planet weighs less than a particle.
    bool stars() const { return std::any_of(bodies.begin(), bodies.end(), [](const PlacedBody& b) { return b.type == BodyType::Star; }); }
    // Two worlds about as big as Pluto, long gone cold. Their own pull is too weak to crush rock, so its strength counts.
    bool small() const { return !scene() && totalMass < 0.05f; }
    bool measured() const { return measuredRock && !small() && !stars() && !galaxies(); }
    units::Unit unit() const { return galaxies() ? units::kGalaxies : units::Unit{stars() ? units::kStarLength : small() ? units::kSmallLength : 1.0}; }
};
constexpr float kSmallMass = float(1.02 * units::kSmallLength * units::kSmallLength * units::kSmallLength);

constexpr float kMinAngle = 0.0f, kMaxAngle = 85.0f;
constexpr float kMinVelocity = 0.8f, kMaxVelocity = 3.0f;
constexpr float kMinMassRatio = 0.02f, kMaxMassRatio = 0.5f;
constexpr float kMinCoreFraction = 0.05f, kMaxCoreFraction = 0.7f;
constexpr float kMostSpin = 9.0f;  // a day of 2.7 hours: much faster, and a planet no longer holds together
constexpr uint32_t kMinParticles = 2048, kMaxParticles = 262144;
constexpr uint32_t kFewestEach = 48;  // particles of the lightest body of a scene. With half of them gone it still counts, see bodies.cpp
// Bodies of a scene. Bigger holes have their tearing distance too far out for the grid of the solver.
constexpr float kLightestPlanet = 0.01f, kHeaviestPlanet = 8.0f, kLightestStar = 0.1f, kHeaviestStar = 60.0f;
constexpr float kLightestHole = 1e-6f, kHeaviestHole = 2e7f, kHeaviestNearPlanets = 10.0f;
constexpr float kSceneReach = 1500.0f;  // nothing starts further out than that
constexpr float kLightestGalaxy = 100.0f, kHeaviestGalaxy = 5000.0f, kGalaxyReach = 40.0f;
constexpr size_t kMostGalaxies = 4;            // two bits of a particle tell which one it is from
constexpr uint32_t kFewestInGalaxies = 32768;  // with fewer particles a disc does not hold together
constexpr double kApart = 1.05;         // distance of two at least, over the sum of their radii
constexpr uint32_t kIsEarth = 99;      // as an ordinal: the only planet of a scene that weighs one Earth, which has a name
constexpr uint32_t kIsMilkyWay = 1, kIsAndromeda = 2, kIsMilkomeda = 3;  // the same of galaxies: these two, and what they become
constexpr float kMilkyWaySuns = 1010, kAndromedaSuns = 1400;             // billions, as they are in galaxy.cpp

ImpactParams sanitized(ImpactParams p);
// All particles weigh the same: so many it takes that the lightest body of a scene still is one, and weighs what it was given.
uint32_t fewestFor(const ImpactParams& p);
double massOf(const PlacedBody& b, const units::Unit& unit);
double planetRadius(double earths);  // in R_earth, near enough to place one. The solver's is worked out from the inside
double horizonOf(double mass, const units::Unit& unit);  // of a black hole

struct BodyState {
    double mass = 0, radius = 0, coreRadius = 0;  // the radius of a black hole is its horizon
    Vec3d pos, vel;
    uint32_t particles = 0, coreParticles = 0;
    double spin = 0;      // radians per code time about the z axis, against the orbit below 0
    double flatness = 0;  // how much shorter the axis of the turning body is than its equator, 0 = round
    double bulge = 0;     // how much more it takes to turn it about that axis than about another, over its mass
    double equator() const;
    double angularMomentum = 0;  // of the turning alone, along z
    BodyType type = BodyType::Planet;
    uint32_t id = 0;             // in a scene: 1 is the heaviest body, then as they were listed
    uint32_t ordinal = 0;        // which of its type it is, 0 = the only one, or kIsEarth
    double reach = 0;            // of a black hole: matter that comes this close is swallowed. Half as near its pull fades
    double most = 0;             // of the others: the radius that holds most of the particles
    bool point = false;          // a planet beside stars: lighter than one of their particles, it goes its way as a heavy point
    bool solid() const { return type != BodyType::Hole && !point; }  // made of particles
};
constexpr double kMostShare = 0.92;

struct Staging {
    ImpactParams params;
    BodyState target, impactor;
    double contactDistance = 0;    // between the centers when the equators touch
    double escapeSpeed = 0;        // mutual, at contact
    TrajectoryPrediction approach; // impactor relative to target
    double impactParameter = 0;    // sin(angle)
    double angularMomentum = 0;    // about the center of mass
    double velocityAtInfinity = 0; // 0 when bound
    // Of a scene: all its bodies as they were listed. The first two that are made of particles are above as well, and what
    // is told there about an approach is about the first two that meet.
    std::vector<BodyState> bodies;
    Forecast forecast;
    double mass = 0;               // of all particles
    GalaxySplit split;             // of the particles of galaxies
    struct { uint32_t particle = 0; Vec3d pos, vel; } sun;  // the one of them that stands for ours, and where it starts
    const BodyState* find(uint32_t id) const;
    // Small worlds: their way until shortly before they touch, that of the impactor as the target sees it. That far apart they
    // pull on each other as points do and are too stiff to give way, so nothing about them has to be calculated but where they
    // are. The second one starts from somewhere on that way, where they were found so, and takes `most` at most.
    std::vector<Waypoint> coast() const;
    std::vector<Waypoint> coast(const Vec3d& r, const Vec3d& v, double most) const;
    // The bodies made of particles, in the order of those, and the heavy points: black holes, and planets beside stars.
    std::vector<const BodyState*> solid() const;
    std::vector<const BodyState*> points() const;
};

// Of a scene of galaxies, see galaxy_scene.cpp: how each of them stands, and what homes() tells about their particles.
std::vector<GalaxyPlace> galaxiesOf(const Staging& s);
std::vector<uint32_t> galaxyHomes(const std::vector<ParticleInit>& around, const Staging& s);

class ScenarioBuilder {
public:
    // Recomputes only what changed; angle and velocity edits do not rebuild the planets.
    const Staging& stage(const ImpactParams& params);
    // Particles in the center-of-mass frame at t = 0, bodies at rest (bulk velocity is applied at launch).
    void particles(std::vector<ParticleInit>& out);
    // Their crust, see crust.h, on planets that have turned so far, in radians.
    std::vector<uint8_t> crust(double targetTurned = 0, double impactorTurned = 0) const;
    // Where each particle was when its planet was built, and how hot, for planets that have turned so far. Packed as
    // shaders/world.glsl reads it, two words for each. A planet's core comes first, and both from the inside out. In a scene
    // of stars places count in radii of the body, and entropy takes the place of heat, see publish_gas.glsl.
    std::vector<uint32_t> homes(double targetTurned = 0, double impactorTurned = 0) const;
    // Where the disc of each star is seen to end, in its radii. `hides`: optical depth times area of a particle.
    std::vector<float> rims(double eta, double hides) const;
    // How far from its center the outermost particles of the first body are, that is Earth.
    double top() const { return parts_.empty() || parts_[0].particles.empty() ? 1.0 : length(toDouble(parts_[0].particles.back().pos)); }
    // The temperature in rock and iron of each planet, without the odd values next to where rock and iron meet:
    // a + b r^2 + c r^4 in Kelvin, r = 1 at the edge of the layer.
    std::array<Vec4f, FITS> homeHeat() const;
    // The nets over them, for planets that have turned so far.
    Net net(double targetTurned = 0, double impactorTurned = 0) const;
    // Another number for every other set of particles, whatever else changes about the planets.
    uint64_t placement() const { return placement_; }
    const Staging& staging() const { return staging_; }

private:
    const Staging& stageScene(const ImpactParams& p);
    const Staging& stageGalaxies(const ImpactParams& p);  // galaxy_scene.cpp

    Staging staging_;
    PlanetProfile target_, impactor_;
    // The particles of each body around its center, and in a scene also what they were made for.
    struct Part {
        std::vector<ParticleInit> particles;
        PlacedBody made;
        double particleMass = 0;
        BodyState body;
    };
    std::vector<Part> parts_;
    float builtRatio_ = -1, builtCore_ = -1, builtMass_ = -1;
    bool builtMeasured_ = false;
    uint64_t builtSeed_ = 0;
    uint32_t builtCount_ = 0;
    uint64_t placement_ = 0;
    // Galaxies, each around the origin and at rest, and what they were made for.
    std::vector<ParticleInit> stars_;
    GalaxySplit split_;
    uint32_t sun_ = 0;  // among them
    std::vector<float> builtWeights_;
};

}  // namespace theia

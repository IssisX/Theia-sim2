#include "core/scenario.h"

#include <numeric>

#include "core/crust.h"
#include "core/star.h"
#include "core/units.h"
#include "shared/gas.h"
#include "shared/hole.h"
#include "shared/render_types.h"

namespace theia {
namespace {

// Center separation at t = 0, in contact distances. Far enough to see both bodies,
// near enough that tides before staging are small.
constexpr double kStartSeparation = 2.6;
constexpr double kCoastUntil = 1.03;              // distances of contact
constexpr double kLongestCoast = 40, kCoastLeg = 0.2;  // code time

// Runs the approach backwards from contact so that the forward run lands on the requested
// angle and speed.
void approachFromContact(double angle, double speed, double mu, double rc, double r0, Vec3d& pos, Vec3d& vel) {
    Vec3d r{rc, 0, 0};
    Vec3d v{speed * std::cos(angle), -speed * std::sin(angle), 0};  // time-reversed: moving outward
    auto accel = [mu](const Vec3d& p) {
        const double d = length(p);
        return p * (-mu / (d * d * d));
    };
    Vec3d a = accel(r);
    for (int i = 0; i < 400000 && length(r) < r0; ++i) {
        const double d = length(r);
        const double dt = 0.001 * std::min(std::sqrt(d * d * d / mu), d / std::max(length(v), 1e-9));
        const Vec3d v0 = v, r1 = r;
        v += a * (0.5 * dt);
        r += v * dt;
        a = accel(r);
        v += a * (0.5 * dt);
        if (length(r) > r0) {
            const double f = (r0 - d) / std::max(length(r) - d, 1e-12);
            r = lerp(r1, r, f);
            v = lerp(v0, v, f);
            break;
        }
        if (dot(r, v) <= 0 && d > rc * 1.05) break;  // slow bound orbit: start from its apoapsis
    }
    // Undo time reversal and rotate so the impactor starts on the +x axis.
    const double phi = -std::atan2(r.y, r.x), c = std::cos(phi), s = std::sin(phi);
    pos = {length(r), 0, 0};
    vel = Vec3d{v.x * c - v.y * s, v.x * s + v.y * c, 0} * -1.0;
}

// Half axes of a body squeezed along z without a change of volume, for a radius of 1.
double wide(double flatness) { return std::pow(1.0 - flatness, -1.0 / 3.0); }
double high(double flatness) { return std::pow(1.0 - flatness, 2.0 / 3.0); }

// The iron core sits deeper in the planet's pull and stays rounder than the surface.
constexpr double kCoreFlatness = 0.75;
double flatnessAt(double surface, double share) { return surface * (kCoreFlatness + (1.0 - kCoreFlatness) * std::min(share, 1.0)); }

uint32_t inCore(const std::vector<ParticleInit>& particles) {
    return uint32_t(std::count_if(particles.begin(), particles.end(), [](const ParticleInit& q) { return (q.material & 1) != 0; }));
}

BodyState bodyOf(const PlanetProfile& p, float turns, const std::vector<ParticleInit>& particles) {
    BodyState b{p.mass, p.radius, p.coreRadius, {}, {}, uint32_t(particles.size()), inCore(particles)};
    b.spin = 2.0 * kPi * turns / units::fromHours(24.0);
    // The pull outward at the equator as a share of gravity. Settled planets come out this flat, up to 0.4 of it.
    b.flatness = b.spin * b.spin * p.radius * p.radius * p.radius / p.mass;
    double inertia = 0;
    for (size_t i = 1; i < p.samples.size(); ++i) {
        const ProfileSample &a = p.samples[i - 1], &z = p.samples[i];
        const double r = 0.5 * (a.r + z.r), flat = flatnessAt(b.flatness, r / p.radius), out = r * wide(flat), up = r * high(flat);
        inertia += 2.0 / 3.0 * out * out * (z.m - a.m);
        b.bulge += (out * out - up * up) / 3.0 * (z.m - a.m) / p.mass;
    }
    b.angularMomentum = inertia * b.spin;
    return b;
}

// How long before the bodies of a scene meet it can be told where they go.
constexpr double kForeseen = 60.0, kForeseenStars = 120.0;

// Matter that comes close to a black hole orbits it so fast that nobody could follow every turn, so it is swallowed from
// there on: where a turn takes 2 pi times this long, or in any case at three horizons, inside of which no orbit lasts.
constexpr double kFastest = 0.01, kFastestStars = 0.02;
double reachOf(const BodyState& hole, bool stars) {
    return std::max(kLastOrbit * hole.radius, std::cbrt(hole.mass * std::pow(stars ? kFastestStars : kFastest, 2)));
}

}  // namespace

double BodyState::equator() const { return radius * wide(flatness); }

const BodyState* Staging::find(uint32_t id) const {
    const auto b = std::find_if(bodies.begin(), bodies.end(), [id](const BodyState& x) { return x.id == id; });
    return b == bodies.end() ? nullptr : &*b;
}

std::vector<const BodyState*> Staging::solid() const {
    if (bodies.empty()) return {&target, &impactor};
    std::vector<const BodyState*> out;
    for (const BodyState& b : bodies)
        if (b.solid()) out.push_back(&b);
    return out;
}

std::vector<const BodyState*> Staging::points() const {
    std::vector<const BodyState*> out;
    for (const BodyState& b : bodies)
        if (!b.solid()) out.push_back(&b);
    return out;
}

std::vector<Waypoint> Staging::coast() const { return coast(impactor.pos - target.pos, impactor.vel - target.vel, kLongestCoast); }

std::vector<Waypoint> Staging::coast(const Vec3d& r, const Vec3d& v, double most) const {
    if (!params.small()) return {};
    // Particles of the two feel each other from `reach` on, and before that the rock gets a moment to bear the pull of the other.
    const double reach = 2.0 * kSmoothing * std::cbrt(mass / params.particleCount / kSurfaceDensity);
    return theia::coast(r, v, target.mass + impactor.mass, target.bulge + impactor.bulge,
                        kCoastUntil * contactDistance + 1.25 * reach, most, kCoastLeg);
}

double massOf(const PlacedBody& b, const units::Unit& unit) {
    return double(b.mass) * (b.type == BodyType::Planet ? 1.0 : b.type == BodyType::Galaxy ? 1e9 * units::kSunEarths : units::kSunEarths) / unit.mass();
}
double planetRadius(double earths) { return 1.033 * std::pow(earths, 0.27); }
double horizonOf(double mass, const units::Unit& unit) { return 2.0 * mass / (unit.light() * unit.light()); }

ImpactParams sanitized(ImpactParams p) {
    auto fix = [](float v, float lo, float hi, float def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
    if (p.galaxies()) {
        std::erase_if(p.bodies, [](const PlacedBody& b) { return b.type != BodyType::Galaxy; });
        if (p.bodies.size() > kMostGalaxies) p.bodies.resize(kMostGalaxies);
    }
    const bool stars = p.stars(), galaxies = p.galaxies();
    const size_t given = p.bodies.size();
    uint32_t holes = 0;
    std::erase_if(p.bodies, [&](const PlacedBody& b) { return b.type == BodyType::Hole && ++holes > MAX_HOLES; });
    if (p.bodies.size() > kMostBodies) p.bodies.resize(kMostBodies);
    // Alone, black holes have nothing that could be seen.
    if (std::all_of(p.bodies.begin(), p.bodies.end(), [](const PlacedBody& b) { return b.type == BodyType::Hole; })) p.bodies.clear();
    for (PlacedBody& b : p.bodies) {
        if (p.bodies.size() != given) b.told = 0;  // about bodies that have other numbers now
        b.mass = b.type == BodyType::Planet ? fix(b.mass, kLightestPlanet, kHeaviestPlanet, 1.0f)
               : b.type == BodyType::Star   ? fix(b.mass, kLightestStar, kHeaviestStar, 1.0f)
               : b.type == BodyType::Galaxy ? fix(b.mass, kLightestGalaxy, kHeaviestGalaxy, 1000.0f)
                                            : fix(b.mass, kLightestHole, stars ? kHeaviestHole : kHeaviestNearPlanets, 1.0f);
        b.coreFraction = fix(b.coreFraction, kMinCoreFraction, kMaxCoreFraction, 0.30f);
        const float reach = galaxies ? kGalaxyReach : kSceneReach;
        for (float* v : {&b.pos.x, &b.pos.y, &b.pos.z}) *v = fix(*v, -reach, reach, 0.0f);
        const float light = float(p.unit().light());
        for (float* v : {&b.vel.x, &b.vel.y, &b.vel.z}) *v = fix(*v, -light, light, 0.0f);
    }
    p.angleDeg = fix(p.angleDeg, kMinAngle, kMaxAngle, 45.0f);
    p.velocity = fix(p.velocity, kMinVelocity, kMaxVelocity, 1.05f);
    p.massRatio = fix(p.massRatio, kMinMassRatio, kMaxMassRatio, 0.13f);
    p.coreFraction = fix(p.coreFraction, kMinCoreFraction, kMaxCoreFraction, 0.30f);
    p.totalMass = p.small() ? kSmallMass : fix(p.totalMass, 0.1f, 2.0f, 1.02f);
    p.targetSpin = fix(p.targetSpin, -kMostSpin, kMostSpin, 0.0f);
    p.impactorSpin = fix(p.impactorSpin, -kMostSpin, kMostSpin, 0.0f);
    p.coolingBoost = fix(p.coolingBoost, 0.0f, 1.0e5f, 500.0f);
    p.particleCount = std::clamp(p.particleCount, kMinParticles, kMaxParticles);
    return p;
}

uint32_t fewestFor(const ImpactParams& p) {
    if (p.galaxies()) return kFewestInGalaxies;
    double all = 0, lightest = 0;
    for (const PlacedBody& b : p.bodies) {
        if (b.type != (p.stars() ? BodyType::Star : BodyType::Planet)) continue;
        all += b.mass;
        lightest = lightest > 0 ? std::min(lightest, double(b.mass)) : b.mass;
    }
    if (lightest <= 0) return kMinParticles;
    // In steps, or all particles would be made anew with every bit that a finger moves on the weight of a body.
    const double fewest = std::exp2(std::ceil(4 * std::log2(kFewestEach * all / lightest)) / 4);
    return uint32_t(std::clamp(fewest, double(kMinParticles), double(kMaxParticles)));
}

const Staging& ScenarioBuilder::stage(const ImpactParams& raw) {
    const ImpactParams p = sanitized(raw);
    if (p.galaxies()) return stageGalaxies(p);
    if (p.scene()) return stageScene(p);
    const bool bodies = p.massRatio != builtRatio_ || p.coreFraction != builtCore_ || p.totalMass != builtMass_ ||
                        p.measured() != builtMeasured_;
    const bool placement = bodies || p.seed != builtSeed_ || p.particleCount != builtCount_;
    if (bodies) {
        const double mass = double(p.totalMass) / p.unit().mass();
        target_ = solveProfile(mass * (1.0 - p.massRatio), p.coreFraction, p.measured(), p.small());
        impactor_ = solveProfile(mass * p.massRatio, p.coreFraction, p.measured(), p.small());
    }
    if (placement) {
        const uint32_t n2 = uint32_t(std::lround(double(p.particleCount) * p.massRatio));
        parts_ = std::vector<Part>(2);
        parts_[0].particles = placeParticles(target_, p.particleCount - n2, false, p.seed);
        parts_[1].particles = placeParticles(impactor_, n2, true, p.seed ^ 0x5bd1e995u);
        builtRatio_ = p.massRatio;
        builtCore_ = p.coreFraction;
        builtMass_ = p.totalMass;
        builtMeasured_ = p.measured();
        builtSeed_ = p.seed;
        builtCount_ = p.particleCount;
        ++placement_;
    }

    Staging& s = staging_;
    s.params = p;
    s.bodies.clear();
    s.forecast = {};
    s.mass = double(p.totalMass) / p.unit().mass();
    s.target = bodyOf(target_, p.targetSpin, parts_[0].particles);
    s.impactor = bodyOf(impactor_, p.impactorSpin, parts_[1].particles);
    const double mu = s.target.mass + s.impactor.mass;
    s.contactDistance = s.target.equator() + s.impactor.equator();
    s.escapeSpeed = std::sqrt(2.0 * mu / s.contactDistance);

    Vec3d rel, vel;
    if (p.custom) {
        // A NaN or infinite drag must not reach the particles; such a component counts as zero.
        auto finite = [](const Vec3f& v) {
            auto f = [](float x) { return std::isfinite(x) ? std::clamp(x, -1.0e3f, 1.0e3f) : 0.0f; };
            return Vec3d{f(v.x), f(v.y), f(v.z)};
        };
        rel = finite(p.customPos);
        vel = finite(p.customVel);
        // Keep the bodies apart at t = 0 whatever the user dragged.
        const double d = length(rel), minD = 1.35 * s.contactDistance;
        if (d < minD) rel = d > 1e-6 ? rel * (minD / d) : Vec3d{minD, 0, 0};
    } else {
        approachFromContact(p.angleDeg * kPi / 180.0, p.velocity * s.escapeSpeed, mu, s.contactDistance,
                            kStartSeparation * s.contactDistance, rel, vel);
    }
    // A launch by hand can go around the other way, and the spins are given against its orbit.
    if (cross(rel, vel).z < 0)
        for (BodyState* b : {&s.target, &s.impactor}) b->spin = -b->spin, b->angularMomentum = -b->angularMomentum;
    const double f1 = s.impactor.mass / mu, f2 = s.target.mass / mu;
    s.target.pos = rel * -f1;
    s.target.vel = vel * -f1;
    s.impactor.pos = rel * f2;
    s.impactor.vel = vel * f2;

    s.approach = predictTrajectory(rel, vel, mu, s.contactDistance, p.custom ? 40.0 : 12.0, 192);
    s.impactParameter = s.approach.hits ? std::sin(s.approach.impactAngleDeg * kPi / 180.0)
                                        : s.approach.closestApproach / s.contactDistance;
    s.angularMomentum = length(cross(rel, vel) * (s.target.mass * s.impactor.mass / mu) +
                               Vec3d{0, 0, s.target.angularMomentum + s.impactor.angularMomentum});
    const double e = s.approach.elements.energy;
    s.velocityAtInfinity = e > 0 ? std::sqrt(2.0 * e) : 0.0;
    return s;
}

const Staging& ScenarioBuilder::stageScene(const ImpactParams& p) {
    const units::Unit unit = p.unit();
    const bool stars = p.stars();
    Staging& s = staging_;
    s = {};
    s.params = p;
    // Beside a star a planet weighs less than a particle does.
    const auto solid = [&](const PlacedBody& b) { return b.type == (stars ? BodyType::Star : BodyType::Planet); };
    size_t solids = 0;
    for (const PlacedBody& b : p.bodies)
        if (solid(b)) s.mass += massOf(b, unit), ++solids;

    // Every particle weighs the same, so each body gets its share of them.
    const double particleMass = s.mass / p.particleCount;
    bool changed = builtRatio_ >= 0 || solids != parts_.size() || p.seed != builtSeed_ || p.measured() != builtMeasured_;
    if (changed) parts_ = std::vector<Part>(solids);
    builtRatio_ = -1;  // the crash of two planets has to start anew after this
    builtSeed_ = p.seed;
    builtMeasured_ = p.measured();
    double share = 0;
    uint32_t given = 0;
    size_t k = 0;
    for (const PlacedBody& b : p.bodies) {
        const double mass = massOf(b, unit);
        if (b.type == BodyType::Hole) {
            BodyState hole;
            hole.type = b.type;
            hole.mass = mass;
            hole.radius = horizonOf(mass, unit);
            hole.reach = reachOf(hole, stars);
            s.bodies.push_back(hole);
            continue;
        }
        if (!solid(b)) {
            BodyState planet;
            planet.mass = mass;
            planet.radius = planetRadius(b.mass) / unit.length;
            planet.reach = 2 * planet.radius;
            planet.point = true;
            s.bodies.push_back(planet);
            continue;
        }
        Part& part = parts_[k];
        share += mass;
        const uint32_t upTo = k + 1 == solids ? p.particleCount : uint32_t(std::lround(share / particleMass)), count = upTo - given;
        const uint64_t seed = p.seed ^ (k * 0x5bd1e995u);
        given = upTo;
        if (part.particles.size() != count || part.particleMass != particleMass || !part.made.sameMatter(b)) {
            if (b.type == BodyType::Star) {
                Star star = makeStar(mass, count, kSoftening * usualSpacing(particleMass, true), seed);
                part.particles = std::move(star.particles);
                part.body = {star.mass, star.radius, star.coreRadius, {}, {}, count, inCore(part.particles)};
            } else {
                const PlanetProfile planet = solveProfile(mass, b.coreFraction, p.measured());
                part.particles = placeParticles(planet, count, false, seed);
                part.body = bodyOf(planet, 0, part.particles);
            }
            for (ParticleInit& q : part.particles) q.material |= uint32_t(k) << 1;
            part.body.type = b.type;
            part.body.most = count ? double(length(part.particles[size_t(kMostShare * (count - 1))].pos)) : 0.0;  // from the inside out
            part.made = b;
            part.particleMass = particleMass;
            changed = true;
        }
        s.bodies.push_back(part.body);
        ++k;
    }
    placement_ += changed;

    // Which is which: the heaviest comes first, and those of a type are counted if there are several.
    const size_t n = s.bodies.size();
    const auto earthly = [&](size_t i) { return p.bodies[i].type == BodyType::Planet && p.bodies[i].mass == 1; };
    size_t earth = n, earths = 0;
    for (size_t i = 0; i < n; ++i)
        if (earthly(i)) earth = i, ++earths;
    if (earths > 1) earth = n;
    const size_t main = size_t(std::max_element(s.bodies.begin(), s.bodies.end(), [](const BodyState& a, const BodyState& b) { return a.mass < b.mass; }) - s.bodies.begin());
    uint32_t next = 2;
    for (size_t i = 0; i < n; ++i) {
        BodyState& b = s.bodies[i];
        b.id = i == main ? 1 : next++;
        uint32_t before = 0, alike = 0;
        for (size_t k = 0; k < n; ++k)
            if (k != earth && s.bodies[k].type == b.type) ++alike, before += k < i;
        b.ordinal = i == earth ? kIsEarth : alike > 1 ? before + 1 : 0;
        b.pos = toDouble(p.bodies[i].pos);
        b.vel = toDouble(p.bodies[i].vel);
    }
    // Neither two balls can be in one place nor two black holes, whatever the user dragged. A hole may well be inside a ball.
    for (int round = 0; round < 60; ++round) {
        bool moved = false;
        for (size_t i = 0; i < n; ++i)
            for (size_t j = 0; j < i; ++j) {
                BodyState &a = s.bodies[i], &b = s.bodies[j];
                const bool hole = a.type == BodyType::Hole;
                if (hole != (b.type == BodyType::Hole)) continue;
                const Vec3d way = a.pos - b.pos;
                const double d = length(way), least = kApart * (hole ? kLastOrbit : 1.0) * (a.radius + b.radius);
                if (d >= least) continue;
                const Vec3d out = (d > 1e-6 ? way / d : Vec3d{1, 0, 0}) * ((least - d) * 1.001 / (a.mass + b.mass));
                a.pos += out * b.mass;
                b.pos -= out * a.mass;
                moved = true;
            }
        if (!moved) break;
    }
    // Around the center of mass, at rest as a whole.
    double mass = 0;
    Vec3d center, drift;
    for (const BodyState& b : s.bodies) mass += b.mass, center += b.pos * b.mass, drift += b.vel * b.mass;
    std::vector<Mover> movers;
    Vec3d spin;
    for (BodyState& b : s.bodies) {
        b.pos -= center / mass;
        b.vel -= drift / mass;
        const bool hole = b.type == BodyType::Hole;
        movers.push_back({b.pos, b.vel, b.mass, hole ? 0.0 : b.radius, hole ? b.radius : 0.0, b.point});
        spin += cross(b.pos, b.vel) * b.mass;
    }
    s.angularMomentum = length(spin);

    const std::vector<const BodyState*> made = s.solid();
    s.target = *made[0];
    if (solids > 1) s.impactor = *made[1];
    s.forecast = forecast(movers, stars ? kForeseenStars : kForeseen, 240);
    const Meeting& m = s.forecast.first;
    if (m.a < 0) return s;
    const Mover &a = movers[size_t(m.a)], &b = movers[size_t(m.b)];
    s.contactDistance = a.horizon > 0 ? b.tornAt(a) : b.horizon > 0 ? a.tornAt(b) : a.radius + b.radius;
    s.escapeSpeed = std::sqrt(2.0 * (a.mass + b.mass) / std::max(s.contactDistance, 1e-9));
    s.approach.hits = m.touch;
    s.approach.contactTime = m.time;
    s.approach.contactPos = m.at;
    s.approach.impactSpeed = m.speed;
    s.approach.closestApproach = m.distance;
    return s;
}

void ScenarioBuilder::particles(std::vector<ParticleInit>& out) {
    if (staging_.params.galaxies()) {
        out = stars_;
        return put(out, galaxiesOf(staging_));
    }
    out.clear();
    out.reserve(staging_.params.particleCount);
    auto append = [&out](const std::vector<ParticleInit>& src, const BodyState& b) {
        const Vec3f o = toFloat(b.pos);
        for (ParticleInit q : src) {
            if (b.flatness > 0) {
                const double f = flatnessAt(b.flatness, length(q.pos) / b.radius);
                const float x = float(wide(f)), z = float(high(f)), slope = length(q.surface);
                q.pos = {q.pos.x * x, q.pos.y * x, q.pos.z * z};
                const Vec3f normal{q.surface.x / x, q.surface.y / x, q.surface.z / z};
                if (slope > 0) q.surface = normal * (slope / length(normal));
            }
            q.pos += o;
            out.push_back(q);
        }
    };
    const std::vector<const BodyState*> bodies = staging_.solid();
    for (size_t k = 0; k < parts_.size(); ++k) append(parts_[k].particles, *bodies[k]);
}

std::vector<uint32_t> ScenarioBuilder::homes(double targetTurned, double impactorTurned) const {
    if (staging_.params.galaxies()) return galaxyHomes(stars_, staging_);
    std::vector<uint32_t> out;
    out.reserve(2 * size_t(staging_.params.particleCount));
    const auto snorm = [](double v) { return uint32_t(int32_t(std::lround(std::clamp(v / double(HOME_REACH), -1.0, 1.0) * 32767.0))) & 0xFFFFu; };
    const bool stars = staging_.params.stars();
    const auto append = [&](const std::vector<ParticleInit>& particles, double turned, double unit) {
        const double c = std::cos(turned) / unit, s = std::sin(turned) / unit;
        for (const ParticleInit& q : particles) {
            const double hot = stars ? (gasEntropy(q.foundRho, 1e-6f * q.tempK) - HOME_ENTROPY_FROM) / HOME_ENTROPY : double(q.tempK) / double(RAMP_MAX_KELVIN);
            out.push_back(snorm(c * q.pos.x + s * q.pos.y) | snorm(c * q.pos.y - s * q.pos.x) << 16);
            out.push_back(snorm(q.pos.z / unit) | uint32_t(std::lround(std::clamp(hot, 0.0, 1.0) * 65535.0)) << 16);
        }
    };
    const std::vector<const BodyState*> bodies = staging_.solid();
    for (size_t k = 0; k < parts_.size(); ++k)
        append(parts_[k].particles, k == 0 ? targetTurned : k == 1 ? impactorTurned : 0, stars ? bodies[k]->radius : 1.0);
    return out;
}

// The outside of a star is so thin that it takes many particles to be there at all, so the disc of few ends farther in.
// Seen from all sides at once, each particle is spread over a ring, as wide as itself.
std::vector<float> ScenarioBuilder::rims(double eta, double hides) const {
    std::vector<float> out;
    if (!staging_.params.stars()) return out;
    const std::vector<const BodyState*> bodies = staging_.solid();
    for (size_t k = 0; k < parts_.size(); ++k) {
        const std::vector<ParticleInit>& particles = parts_[k].particles;
        const double radius = bodies[k]->radius;
        const size_t each = particles.size() / 20000 + 1;  // one stands for so many
        constexpr int kSides = 6, kBins = 60;
        double thick[kBins] = {};  // what is in the way from 0.5 to 1.1 radii beside the middle
        for (size_t i = 0; i < particles.size(); i += each) {
            const ParticleInit& q = particles[i];
            const double r = length(q.pos) / radius, wide = 0.58 * eta * std::cbrt(parts_[k].particleMass / std::max(q.foundRho, 1e-12f)) / radius;
            for (int side = 0; r > 0.4 && side < kSides; ++side) {
                const double up = (side + 0.5) / kSides, aside = r * std::sqrt(1 - up * up);
                for (int b = 0; b < kBins; ++b) {
                    const double at = 0.5 + 0.01 * b, x = (at - aside) / wide;
                    if (std::abs(x) < 3) thick[b] += double(each) * std::exp(-0.5 * x * x) / (kSides * 2.507 * wide * 2 * kPi * at);
                }
            }
        }
        int b = kBins - 1;
        while (b > 0 && thick[b] * hides / (radius * radius) < 0.6) --b;
        out.push_back(float(0.5 + 0.01 * b));
    }
    return out;
}

std::array<Vec4f, FITS> ScenarioBuilder::homeHeat() const {
    std::array<Vec4f, FITS> out{};
    const std::vector<const BodyState*> bodies = staging_.solid();
    for (size_t k = 0; k < std::min(out.size(), 2 * parts_.size()); ++k) {
        const BodyState& b = *bodies[k / 2];
        const std::vector<ParticleInit>& particles = parts_[k / 2].particles;
        const bool iron = k % 2;
        const double edge = iron ? b.coreRadius : b.radius, from = iron ? 0 : b.coreRadius;
        const double apart = b.radius * std::cbrt(4.19 / std::max(double(particles.size()), 1.0));
        // Least squares over the particles that have only their own kind around them, or over all if there are none.
        double m[3][4]{};
        for (const double margin : {1.6 * apart, 0.0}) {
            for (uint32_t i = iron ? 0 : b.coreParticles, end = iron ? b.coreParticles : uint32_t(particles.size()); i < end; ++i) {
                const double r = length(toDouble(particles[i].pos)), x = r * r / (edge * edge);
                if (margin > 0 && (r < from + margin || (iron && r > edge - margin))) continue;
                const double row[4] = {1, x, x * x, particles[i].tempK};
                for (int y = 0; y < 3; ++y)
                    for (int z = 0; z < 4; ++z) m[y][z] += row[y] * row[z];
            }
            if (m[0][0] >= 200) break;
        }
        for (int y = 0; y < 3; ++y) m[y][y] += 1e-9 * (m[0][0] + 1);
        for (int y = 0; y < 3; ++y)
            for (int o = 0; o < 3; ++o)
                if (o != y) {
                    const double f = m[o][y] / m[y][y];
                    for (int z = y; z < 4; ++z) m[o][z] -= f * m[y][z];
                }
        out[k] = {float(m[0][3] / m[0][0]), float(m[1][3] / m[1][1]), float(m[2][3] / m[2][2]), 0.0f};
    }
    return out;
}

Net ScenarioBuilder::net(double targetTurned, double impactorTurned) const {
    Net out;
    if (staging_.params.stars()) return out;
    uint32_t first = 0;
    const std::vector<const BodyState*> bodies = staging_.solid();
    for (size_t who = 0; who < std::min(parts_.size(), size_t(WORLDS)); ++who) {
        const std::vector<ParticleInit>& particles = parts_[who].particles;
        const uint32_t iron = bodies[who]->coreParticles, all = uint32_t(particles.size());
        const double turned = who == 0 ? targetTurned : who == 1 ? impactorTurned : 0;
        const float c = float(std::cos(turned)), s = float(std::sin(turned));
        for (int layer = 0; layer < 2; ++layer) {
            const uint32_t begin = layer ? 0 : iron, end = layer ? iron : all;
            uint32_t from = end;  // the last shell of particles
            while (from > begin && length(particles[from - 1].pos) > 0.999f * length(particles[end - 1].pos)) --from;
            std::vector<Vec3f> outer;
            outer.reserve(end - from);
            for (uint32_t i = from; i < end; ++i) {
                const Vec3f& p = particles[i].pos;
                outer.push_back({c * p.x + s * p.y, c * p.y - s * p.x, p.z});
            }
            spanNet(out, 2 * int(who) + layer, outer, first + from);
        }
        first += all;
    }
    return out;
}

std::vector<uint8_t> ScenarioBuilder::crust(double targetTurned, double impactorTurned) const {
    std::vector<uint8_t> out;
    if (staging_.params.stars()) return out;
    out.reserve(staging_.params.particleCount);
    auto append = [&](const std::vector<ParticleInit>& particles, const BodyState& b, double turned, uint32_t seed) {
        const RoundPlanet planet{b.radius, b.coreRadius, b.radius * std::cbrt(4.19 / double(particles.size())), seed};
        const float c = float(std::cos(turned)), s = float(std::sin(turned));
        for (const ParticleInit& q : particles)
            out.push_back(crustAt({c * q.pos.x + s * q.pos.y, c * q.pos.y - s * q.pos.x, q.pos.z}, q.material & 1, planet));
    };
    const uint32_t seed = uint32_t(staging_.params.seed);
    const std::vector<const BodyState*> bodies = staging_.solid();
    for (size_t k = 0; k < parts_.size(); ++k)
        append(parts_[k].particles, *bodies[k], k == 0 ? targetTurned : k == 1 ? impactorTurned : 0, seed + 77 * uint32_t(k));
    return out;
}

}  // namespace theia

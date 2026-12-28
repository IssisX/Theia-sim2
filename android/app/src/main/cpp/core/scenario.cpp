#include "core/scenario.h"

#include "core/crust.h"
#include "core/units.h"
#include "shared/render_types.h"

namespace theia {
namespace {

// Center separation at t = 0, in contact distances. Far enough to see both bodies,
// near enough that tides before staging are small.
constexpr double kStartSeparation = 2.6;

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

BodyState bodyOf(const PlanetProfile& p, float turns, const std::vector<ParticleInit>& particles) {
    BodyState b{p.mass, p.radius, p.coreRadius, {}, {}, uint32_t(particles.size())};
    b.coreParticles = uint32_t(std::count_if(particles.begin(), particles.end(), [](const ParticleInit& q) { return (q.material & 1) != 0; }));
    b.spin = 2.0 * kPi * turns / units::fromHours(24.0);
    // The pull outward at the equator as a share of gravity. Settled planets come out this flat, up to 0.4 of it.
    b.flatness = b.spin * b.spin * p.radius * p.radius * p.radius / p.mass;
    double inertia = 0;
    for (size_t i = 1; i < p.samples.size(); ++i) {
        const ProfileSample &a = p.samples[i - 1], &z = p.samples[i];
        const double r = 0.5 * (a.r + z.r), out = r * wide(flatnessAt(b.flatness, r / p.radius));
        inertia += 2.0 / 3.0 * out * out * (z.m - a.m);
    }
    b.angularMomentum = inertia * b.spin;
    return b;
}

}  // namespace

double BodyState::equator() const { return radius * wide(flatness); }

ImpactParams sanitized(ImpactParams p) {
    auto fix = [](float v, float lo, float hi, float def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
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

const Staging& ScenarioBuilder::stage(const ImpactParams& raw) {
    const ImpactParams p = sanitized(raw);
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
        targetParticles_ = placeParticles(target_, p.particleCount - n2, false, p.seed);
        impactorParticles_ = placeParticles(impactor_, n2, true, p.seed ^ 0x5bd1e995u);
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
    s.target = bodyOf(target_, p.targetSpin, targetParticles_);
    s.impactor = bodyOf(impactor_, p.impactorSpin, impactorParticles_);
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

void ScenarioBuilder::particles(std::vector<ParticleInit>& out) {
    out.clear();
    out.reserve(targetParticles_.size() + impactorParticles_.size());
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
    append(targetParticles_, staging_.target);
    append(impactorParticles_, staging_.impactor);
}

std::vector<uint32_t> ScenarioBuilder::homes(double targetTurned, double impactorTurned) const {
    std::vector<uint32_t> out;
    out.reserve(2 * (targetParticles_.size() + impactorParticles_.size()));
    const auto snorm = [](double v) { return uint32_t(int32_t(std::lround(std::clamp(v / double(HOME_REACH), -1.0, 1.0) * 32767.0))) & 0xFFFFu; };
    const auto append = [&](const std::vector<ParticleInit>& particles, double turned) {
        const double c = std::cos(turned), s = std::sin(turned);
        for (const ParticleInit& q : particles) {
            const double heat = std::clamp(double(q.tempK) / double(RAMP_MAX_KELVIN), 0.0, 1.0);
            out.push_back(snorm(c * q.pos.x + s * q.pos.y) | snorm(c * q.pos.y - s * q.pos.x) << 16);
            out.push_back(snorm(q.pos.z) | uint32_t(std::lround(heat * 65535.0)) << 16);
        }
    };
    append(targetParticles_, targetTurned);
    append(impactorParticles_, impactorTurned);
    return out;
}

std::array<Vec4f, 4> ScenarioBuilder::homeHeat() const {
    std::array<Vec4f, 4> out{};
    for (int k = 0; k < 4; ++k) {
        const BodyState& b = k / 2 ? staging_.impactor : staging_.target;
        const std::vector<ParticleInit>& particles = k / 2 ? impactorParticles_ : targetParticles_;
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
    uint32_t first = 0;
    for (int who = 0; who < 2; ++who) {
        const std::vector<ParticleInit>& particles = who ? impactorParticles_ : targetParticles_;
        const uint32_t iron = who ? staging_.impactor.coreParticles : staging_.target.coreParticles, all = uint32_t(particles.size());
        const float c = float(std::cos(who ? impactorTurned : targetTurned)), s = float(std::sin(who ? impactorTurned : targetTurned));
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
            spanNet(out, 2 * who + layer, outer, first + from);
        }
        first += all;
    }
    return out;
}

std::vector<uint8_t> ScenarioBuilder::crust(double targetTurned, double impactorTurned) const {
    std::vector<uint8_t> out;
    out.reserve(targetParticles_.size() + impactorParticles_.size());
    auto append = [&](const std::vector<ParticleInit>& particles, const BodyState& b, double turned, uint32_t seed) {
        const RoundPlanet planet{b.radius, b.coreRadius, b.radius * std::cbrt(4.19 / double(particles.size())), seed};
        const float c = float(std::cos(turned)), s = float(std::sin(turned));
        for (const ParticleInit& q : particles)
            out.push_back(crustAt({c * q.pos.x + s * q.pos.y, c * q.pos.y - s * q.pos.x, q.pos.z}, q.material & 1, planet));
    };
    const uint32_t seed = uint32_t(staging_.params.seed);
    append(targetParticles_, staging_.target, targetTurned, seed);
    append(impactorParticles_, staging_.impactor, impactorTurned, seed + 77);
    return out;
}

}  // namespace theia

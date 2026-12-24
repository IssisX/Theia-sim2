#include "core/scenario.h"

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

}  // namespace

ImpactParams sanitized(ImpactParams p) {
    auto fix = [](float v, float lo, float hi, float def) { return std::isfinite(v) ? std::clamp(v, lo, hi) : def; };
    p.angleDeg = fix(p.angleDeg, kMinAngle, kMaxAngle, 45.0f);
    p.velocity = fix(p.velocity, kMinVelocity, kMaxVelocity, 1.05f);
    p.massRatio = fix(p.massRatio, kMinMassRatio, kMaxMassRatio, 0.13f);
    p.coreFraction = fix(p.coreFraction, kMinCoreFraction, kMaxCoreFraction, 0.30f);
    p.totalMass = fix(p.totalMass, 0.1f, 2.0f, 1.02f);
    p.coolingBoost = fix(p.coolingBoost, 0.0f, 1.0e5f, 500.0f);
    p.particleCount = std::clamp(p.particleCount, kMinParticles, kMaxParticles);
    return p;
}

const Staging& ScenarioBuilder::stage(const ImpactParams& raw) {
    const ImpactParams p = sanitized(raw);
    const bool bodies = p.massRatio != builtRatio_ || p.coreFraction != builtCore_ || p.totalMass != builtMass_;
    const bool placement = bodies || p.seed != builtSeed_ || p.particleCount != builtCount_;
    if (bodies) {
        target_ = solveProfile(double(p.totalMass) * (1.0 - p.massRatio), p.coreFraction);
        impactor_ = solveProfile(double(p.totalMass) * p.massRatio, p.coreFraction);
    }
    if (placement) {
        const uint32_t n2 = uint32_t(std::lround(double(p.particleCount) * p.massRatio));
        targetParticles_ = placeParticles(target_, p.particleCount - n2, false, p.seed);
        impactorParticles_ = placeParticles(impactor_, n2, true, p.seed ^ 0x5bd1e995u);
        builtRatio_ = p.massRatio;
        builtCore_ = p.coreFraction;
        builtMass_ = p.totalMass;
        builtSeed_ = p.seed;
        builtCount_ = p.particleCount;
    }

    Staging& s = staging_;
    s.params = p;
    s.target = {target_.mass, target_.radius, target_.coreRadius, {}, {}, uint32_t(targetParticles_.size())};
    s.impactor = {impactor_.mass, impactor_.radius, impactor_.coreRadius, {}, {}, uint32_t(impactorParticles_.size())};
    const double mu = s.target.mass + s.impactor.mass;
    s.contactDistance = s.target.radius + s.impactor.radius;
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
    const double f1 = s.impactor.mass / mu, f2 = s.target.mass / mu;
    s.target.pos = rel * -f1;
    s.target.vel = vel * -f1;
    s.impactor.pos = rel * f2;
    s.impactor.vel = vel * f2;

    s.approach = predictTrajectory(rel, vel, mu, s.contactDistance, p.custom ? 40.0 : 12.0, 192);
    s.impactParameter = s.approach.hits ? std::sin(s.approach.impactAngleDeg * kPi / 180.0)
                                        : s.approach.closestApproach / s.contactDistance;
    s.angularMomentum = length(cross(rel, vel)) * s.target.mass * s.impactor.mass / mu;
    const double e = s.approach.elements.energy;
    s.velocityAtInfinity = e > 0 ? std::sqrt(2.0 * e) : 0.0;
    return s;
}

void ScenarioBuilder::particles(std::vector<ParticleInit>& out) {
    out.clear();
    out.reserve(targetParticles_.size() + impactorParticles_.size());
    auto append = [&out](const std::vector<ParticleInit>& src, const Vec3d& offset) {
        const Vec3f o = toFloat(offset);
        for (ParticleInit q : src) {
            q.pos += o;
            out.push_back(q);
        }
    };
    append(targetParticles_, staging_.target.pos);
    append(impactorParticles_, staging_.impactor.pos);
}

}  // namespace theia

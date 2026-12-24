#include "core/orbit.h"

#include <limits>

namespace theia {

OrbitalElements elementsFromState(const Vec3d& r, const Vec3d& v, double mu) {
    OrbitalElements e;
    const double rl = length(r);
    if (rl <= 0 || mu <= 0) return e;
    const Vec3d h = cross(r, v);
    const double hl = length(h);
    const Vec3d ev = cross(v, h) / mu - r / rl;
    e.eccentricity = length(ev);
    e.energy = 0.5 * dot(v, v) - mu / rl;
    e.bound = e.energy < 0;
    e.semiMajor = -mu / (2.0 * e.energy);
    e.periapsis = hl * hl / (mu * (1.0 + e.eccentricity));
    e.inclinationDeg = hl > 0 ? std::acos(std::clamp(h.z / hl, -1.0, 1.0)) * 180.0 / kPi : 0.0;
    if (e.bound) {
        e.apoapsis = e.semiMajor * (1.0 + e.eccentricity);
        e.period = 2.0 * kPi * std::sqrt(e.semiMajor * e.semiMajor * e.semiMajor / mu);
    } else {
        e.apoapsis = e.period = std::numeric_limits<double>::infinity();
    }
    return e;
}

TrajectoryPrediction predictTrajectory(Vec3d r, Vec3d v, double mu, double contactDistance, double maxTime,
                                       int maxPoints) {
    TrajectoryPrediction out;
    out.elements = elementsFromState(r, v, mu);
    out.closestApproach = length(r);
    out.path.reserve(size_t(maxPoints));
    out.path.push_back(toFloat(r));

    const double sampleDt = maxTime / std::max(1, maxPoints - 1);
    double t = 0, nextSample = sampleDt;
    auto accel = [mu](const Vec3d& p) {
        const double d = length(p);
        return p * (-mu / (d * d * d));
    };
    Vec3d a = accel(r);
    while (t < maxTime) {
        const double d = length(r);
        if (d <= contactDistance * (1 + 1e-9)) {
            out.hits = true;
            break;
        }
        // Resolve the local free-fall time; velocity-Verlet keeps the orbit closed.
        double dt = std::min(0.004 * std::sqrt(d * d * d / mu), 0.004 * d / std::max(length(v), 1e-9));
        dt = std::min(dt, maxTime - t);
        const Vec3d r0 = r, v0 = v;
        v += a * (0.5 * dt);
        r += v * dt;
        a = accel(r);
        v += a * (0.5 * dt);
        t += dt;
        const double d1 = length(r);
        if (d1 < contactDistance) {
            const double f = (d - contactDistance) / std::max(d - d1, 1e-12);
            r = lerp(r0, r, f);
            v = lerp(v0, v, f);
            t -= dt * (1.0 - f);
            out.hits = true;
        }
        out.closestApproach = std::min(out.closestApproach, length(r));
        if (out.hits) break;
        if (t >= nextSample && int(out.path.size()) < maxPoints - 1) {
            out.path.push_back(toFloat(r));
            nextSample += sampleDt;
        }
        if (dt <= 0) break;
    }
    out.path.push_back(toFloat(r));
    out.contactTime = t;
    out.contactPos = r;
    out.contactVel = v;
    out.impactSpeed = length(v);
    if (out.hits) {
        const double c = -dot(normalize(r), normalize(v));
        out.impactAngleDeg = std::acos(std::clamp(c, -1.0, 1.0)) * 180.0 / kPi;
    }
    return out;
}

}  // namespace theia

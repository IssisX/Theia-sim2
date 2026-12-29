#include "core/orbit.h"

#include <algorithm>
#include <limits>
#include <numeric>
#include <utility>

#include "shared/hole.h"

namespace theia {
namespace {

constexpr double kNearlyTorn = 2.5;  // tearing distances: further out a black hole only bends the way of a body
constexpr int kMostSteps = 20000;
constexpr double kStep = 0.01;       // of the shortest time in which anything changes

// Pull on each body, and the shortest time in which anything changes.
double pullAll(const std::vector<Mover>& bodies, std::vector<Vec3d>& pull) {
    double pace = std::numeric_limits<double>::infinity();
    std::fill(pull.begin(), pull.end(), Vec3d{});
    for (size_t i = 0; i < bodies.size(); ++i)
        for (size_t k = 0; k < i; ++k) {
            const Mover &a = bodies[i], &b = bodies[k];
            const Vec3d way = b.pos - a.pos;
            // Inside each other they are no points any more.
            const double d = std::max(length(way), std::max(0.5 * (a.radius + b.radius), 1e-9)), u = 1.0 / (d * d * d);
            pull[i] += way * (u * b.mass * double(holeGrip(float(std::min(b.horizon / d, 0.9)))));
            pull[k] -= way * (u * a.mass * double(holeGrip(float(std::min(a.horizon / d, 0.9)))));
            pace = std::min({pace, std::sqrt(d * d * d / (a.mass + b.mass)), d / std::max(length(b.vel - a.vel), 1e-9)});
        }
    return pace;
}

// `pull`: of where they are, and then of where they get. Returns the pace there.
double advance(std::vector<Mover>& bodies, std::vector<Vec3d>& pull, double dt) {
    for (size_t i = 0; i < bodies.size(); ++i) {
        bodies[i].vel += pull[i] * (0.5 * dt);
        bodies[i].pos += bodies[i].vel * dt;
    }
    const double pace = pullAll(bodies, pull);
    for (size_t i = 0; i < bodies.size(); ++i) bodies[i].vel += pull[i] * (0.5 * dt);
    return pace;
}

}  // namespace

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

void moveOn(std::vector<Mover>& bodies, double time) {
    constexpr int kMost = 400;  // enough for what is told every few hours
    const size_t n = bodies.size();
    std::vector<Vec3d> pull(n);
    std::vector<Mover> before;
    std::vector<size_t> in(n);  // which black hole each of them has got into, or itself
    std::iota(in.begin(), in.end(), size_t(0));
    double pace = pullAll(bodies, pull), left = std::abs(time);
    for (int k = 0; k < kMost && left > 0; ++k) {
        // Close to a black hole there are not enough of the finest steps. Then all are longer: one leap at the end would throw a
        // body anywhere.
        const double dt = std::min(std::max(kStep * pace, left / (kMost - k)), left);
        before = bodies;
        pace = advance(bodies, pull, std::copysign(dt, time));
        left -= dt;
        bool caught = false;
        for (size_t h = 0; h < n; ++h)
            for (size_t i = 0; i < n; ++i) {
                if (in[i] != i || in[h] != h || bodies[i].horizon >= bodies[h].horizon) continue;
                // Anywhere on the way: a long step can end on the other side of the hole.
                const Vec3d from = before[i].pos - before[h].pos, way = bodies[i].pos - bodies[h].pos - from;
                const double nearest = std::clamp(-dot(from, way) / std::max(dot(way, way), 1e-30), 0.0, 1.0);
                if (length(from + way * nearest) >= bodies[h].horizon) continue;
                std::replace(in.begin(), in.end(), i, h);
                caught = true;
            }
        for (size_t i = 0; i < n; ++i)
            if (in[i] != i) bodies[i].pos = bodies[in[i]].pos, bodies[i].vel = bodies[in[i]].vel;
        if (caught) pace = pullAll(bodies, pull);  // from where it was, the hole would throw it out again
    }
}

Forecast forecast(std::vector<Mover> bodies, double maxTime, int maxPoints) {
    const size_t n = bodies.size();
    Forecast out;
    out.paths.resize(n);
    std::vector<Vec3d> pull(n);
    const double every = maxTime / std::max(1, maxPoints - 1);
    double t = 0, nextPoint = 0;
    // How far apart each two were, and whether they were coming closer.
    std::vector<double> apart(n * n, 0.0);
    std::vector<bool> closing(n * n, false);
    const auto look = [&] {
        for (size_t i = 0; i < n; ++i)
            for (size_t k = 0; k < i; ++k) {
                const Mover &a = bodies[i], &b = bodies[k];
                const double d = length(a.pos - b.pos), was = std::exchange(apart[i * n + k], d);
                const bool hole = a.horizon > 0 || b.horizon > 0;
                const bool touch = d <= (hole ? 3 * (a.horizon + b.horizon) : a.radius + b.radius);
                const bool passed = closing[i * n + k] && d > was;
                closing[i * n + k] = t > 0 ? d < was : dot(a.pos - b.pos, a.vel - b.vel) < 0;
                // Two black holes have nothing to tear.
                const double torn = a.horizon > 0 ? b.tornAt(a) : hole ? a.tornAt(b) : 0.0;
                if (out.first.a < 0 && (touch || (passed && was < kNearlyTorn * torn)))
                    out.first = {int(k), int(i), touch, t, touch ? d : was, length(a.vel - b.vel), (a.pos + b.pos) * 0.5};
                if (touch) return true;
            }
        return false;
    };
    double pace = pullAll(bodies, pull);
    bool over = look();
    for (int step = 0; step < kMostSteps && t < maxTime && !over; ++step) {
        if (t >= nextPoint) {
            for (size_t i = 0; i < n; ++i) out.paths[i].push_back(toFloat(bodies[i].pos));
            nextPoint += every;
        }
        const double dt = std::min(kStep * pace, maxTime - t);
        pace = advance(bodies, pull, dt);
        t += dt;
        over = look();
    }
    for (size_t i = 0; i < n; ++i) out.paths[i].push_back(toFloat(bodies[i].pos));
    out.duration = t;
    return out;
}

}  // namespace theia

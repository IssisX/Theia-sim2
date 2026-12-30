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
constexpr double kRound = 0.07;      // radians that a way turns from one of its points to the next: less than anyone sees
constexpr double kStepAhead = 0.1;   // the same for a quick look ahead, and how many steps that takes at most
constexpr int kMostAhead = 200;

// Pull on each body, and the shortest time in which anything changes. Those that are so close together that this would be
// less than `least` pull each other as if they were inside of each other: that never throws anyone.
double pullAll(const std::vector<Mover>& bodies, std::vector<Vec3d>& pull, double least = 0) {
    double pace = std::numeric_limits<double>::infinity();
    std::fill(pull.begin(), pull.end(), Vec3d{});
    for (size_t i = 0; i < bodies.size(); ++i)
        for (size_t k = 0; k < i; ++k) {
            const Mover &a = bodies[i], &b = bodies[k];
            const Vec3d way = b.pos - a.pos;
            // Inside each other they are no points any more. Two holes pull like one as wide as both, see holes.glsl.
            const double mass = a.mass + b.mass, horizon = a.horizon + b.horizon;
            const double inside = 0.5 * std::max(a.radius + b.radius, kLastOrbit * horizon);
            const double d = std::max({length(way), inside, std::cbrt(mass * least * least), 1e-9});
            const double u = double(holeGrip(float(horizon / d))) / (d * d * d);
            pull[i] += way * (u * b.mass);
            pull[k] -= way * (u * a.mass);
            pace = std::min({pace, std::sqrt(d * d * d / mass), d / std::max(length(b.vel - a.vel), 1e-9)});
        }
    return pace;
}

// `pull`: of where they are, and then of where they get. Returns the pace there.
double advance(std::vector<Mover>& bodies, std::vector<Vec3d>& pull, double dt, double least = 0) {
    for (size_t i = 0; i < bodies.size(); ++i) {
        bodies[i].vel += pull[i] * (0.5 * dt);
        bodies[i].pos += bodies[i].vel * dt;
    }
    const double pace = pullAll(bodies, pull, least);
    for (size_t i = 0; i < bodies.size(); ++i) bodies[i].vel += pull[i] * (0.5 * dt);
    return pace;
}

// When something that starts at `from` and goes `way` first gets nearer than `reach`, as a share of its way. Above 1 if it does not.
double firstWithin(const Vec3d& from, const Vec3d& way, double reach) {
    const double far = dot(from, from) - reach * reach, closing = -dot(from, way), left = closing * closing - dot(way, way) * far;
    if (far < 0) return 0;
    return closing > 0 && left > 0 ? far / (closing + std::sqrt(left)) : 2;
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

std::vector<Waypoint> coast(Vec3d r, Vec3d v, double mu, double bulge, double near, double from, double maxTime, double leg) {
    const auto pull = [=](const Vec3d& p) {
        const double dd = dot(p, p), more = 1.5 * bulge / dd;
        return (p * (1 + more * (1 - 5 * p.z * p.z / dd)) + Vec3d{0, 0, 2 * more * p.z}) * (-mu / (dd * std::sqrt(dd)));
    };
    Vec3d a = pull(r);
    double t = 0;
    const auto step = [&](double most) {
        const double d = length(r), dt = std::min(most, 0.004 * std::min(std::sqrt(d * d * d / mu), d / std::max(length(v), 1e-9)));
        v += a * (0.5 * dt);
        r += v * dt;
        a = pull(r);
        v += a * (0.5 * dt);
        t += dt;
    };
    const Vec3d r0 = r, v0 = v, a0 = a;
    // They may start on their way out, and come back.
    bool closes = dot(r, v) < 0;
    while (t < maxTime && length(r) > near) {
        step(maxTime - t);
        const bool now = dot(r, v) < 0;
        if (closes && !now) break;
        closes = now;
    }
    const double end = t;
    std::vector<Waypoint> out;
    if (end - from < 0.5 * leg) return out;  // not worth it
    r = r0, v = v0, a = a0, t = 0;
    const int legs = int(std::ceil((end - from) / leg));
    for (int k = 0; k <= legs; ++k) {
        const double until = from + (end - from) * k / legs;
        while (until - t > 1e-12) step(until - t);
        out.push_back({until, r, v});
    }
    return out;
}

void moveOn(std::vector<Mover>& bodies, double time) {
    constexpr double kMost = 400;  // steps, enough for what is told every few hours
    // Close to a black hole there are not enough of the finest steps. Then all are longer, and what would change within a few of
    // them pulls more softly: one leap would throw a body anywhere.
    const double step = std::abs(time) / kMost, least = 4 * step;
    const size_t n = bodies.size();
    std::vector<Vec3d> pull(n);
    std::vector<Mover> before;
    struct Catch {
        double when;
        size_t hole, body;
    };
    std::vector<Catch> caught;
    std::vector<size_t> in(n);  // which black hole each of them has got into, or itself
    std::iota(in.begin(), in.end(), size_t(0));
    double pace = pullAll(bodies, pull, least), left = std::abs(time);
    while (left > 0) {
        const double dt = std::min(std::max(kStep * pace, step), left);
        before = bodies;
        pace = advance(bodies, pull, std::copysign(dt, time), least);
        left -= dt;
        // Anywhere on the way: a long step can end on the other side of a hole. Whichever it gets to first has it.
        caught.clear();
        for (size_t h = 0; h < n; ++h)
            for (size_t i = 0; i < n; ++i) {
                if (i == h || in[i] != i || in[h] != h || bodies[h].horizon <= 0 || bodies[i].horizon > bodies[h].horizon) continue;
                const Vec3d from = before[i].pos - before[h].pos;
                const double when = firstWithin(from, bodies[i].pos - bodies[h].pos - from, bodies[h].horizon);
                if (when <= 1) caught.push_back({when, h, i});
            }
        std::sort(caught.begin(), caught.end(), [](const Catch& a, const Catch& b) { return a.when < b.when; });
        for (const Catch& c : caught)
            if (in[c.body] == c.body && in[c.hole] == c.hole) std::replace(in.begin(), in.end(), c.body, c.hole);
        // All that are in one hole go on as one. Each brings its speed along: a hole that has taken in a heavy one does not stay
        // where it was.
        for (size_t h = 0; h < n; ++h) {
            if (std::count(in.begin(), in.end(), h) < 2) continue;
            Mover all{{}, {}, 0};
            for (size_t i = 0; i < n; ++i)
                if (in[i] == h) all.mass += bodies[i].mass, all.pos += bodies[i].pos * bodies[i].mass, all.vel += bodies[i].vel * bodies[i].mass;
            for (size_t i = 0; i < n; ++i)
                if (in[i] == h) bodies[i].pos = all.pos / all.mass, bodies[i].vel = all.vel / all.mass;
        }
        if (!caught.empty()) pace = pullAll(bodies, pull, least);  // from where it was, the hole would throw it out again
    }
}

Forecast forecast(std::vector<Mover> bodies, double maxTime, int maxPoints) {
    const size_t n = bodies.size();
    Forecast out;
    out.paths.resize(n);
    out.times.resize(n);
    out.around.assign(n, std::numeric_limits<double>::infinity());
    std::vector<Vec3d> pull(n);
    const double every = maxTime / std::max(1, maxPoints - 1);
    double t = 0;
    // Which way each of them went at its last point, and how far and about what it has turned since the start.
    std::vector<Vec3d> heading(n), turned(n);
    const auto point = [&](size_t i) {
        const double fast = length(bodies[i].vel);
        const Vec3d was = std::exchange(heading[i], fast > 0 ? bodies[i].vel / fast : Vec3d{});
        turned[i] += cross(was, heading[i]);
        if (length(turned[i]) >= 2 * kPi) out.around[i] = std::min(out.around[i], t);
        out.paths[i].push_back(toFloat(bodies[i].pos));
        out.times[i].push_back(float(t));
    };
    // How far apart each two were, and whether they were coming closer.
    std::vector<double> apart(n * n, 0.0);
    std::vector<bool> closing(n * n, false);
    Meeting aside;
    const auto look = [&] {
        for (size_t i = 0; i < n; ++i)
            for (size_t k = 0; k < i; ++k) {
                const Mover &a = bodies[i], &b = bodies[k];
                const double d = length(a.pos - b.pos), was = std::exchange(apart[i * n + k], d);
                const bool hole = a.horizon > 0 || b.horizon > 0;
                const bool touch = d <= (hole ? kLastOrbit * (a.horizon + b.horizon) : a.radius + b.radius);
                const bool passed = closing[i * n + k] && d > was;
                closing[i * n + k] = t > 0 ? d < was : dot(a.pos - b.pos, a.vel - b.vel) < 0;
                // Two black holes have nothing to tear.
                const double torn = a.horizon > 0 ? b.tornAt(a) : hole ? a.tornAt(b) : 0.0;
                const bool minor = a.minor || b.minor;
                Meeting& m = minor ? aside : out.first;
                if (m.a < 0 && (touch || (passed && was < kNearlyTorn * torn)))
                    m = {int(k), int(i), touch, t, touch ? d : was, length(a.vel - b.vel), (a.pos + b.pos) * 0.5};
                if (touch && !minor) return true;
            }
        return false;
    };
    double pace = pullAll(bodies, pull);
    bool over = look();
    for (int step = 0; step < kMostSteps && t < maxTime && !over; ++step) {
        for (size_t i = 0; i < n; ++i)
            if (out.times[i].empty() || t >= out.times[i].back() + every || dot(heading[i], bodies[i].vel) < std::cos(kRound) * length(heading[i]) * length(bodies[i].vel))
                point(i);
        const double dt = std::min(kStep * pace, maxTime - t);
        pace = advance(bodies, pull, dt);
        t += dt;
        over = look();
    }
    for (size_t i = 0; i < n; ++i) point(i);
    out.duration = t;
    if (out.first.a < 0) out.first = aside;
    return out;
}

std::vector<Vec3f> Forecast::way(size_t body, double until, double from) const {
    const std::vector<Vec3f>& at = paths[body];
    const std::vector<float>& when = times[body];
    std::vector<Vec3f> out;
    const auto passed = [&](double t) { return size_t(std::upper_bound(when.begin(), when.end(), float(t)) - when.begin()); };
    const auto cut = [&](size_t next, double t) {  // where it is between two of the points
        if (next > 0 && next < at.size() && float(t) > when[next - 1])
            out.push_back(lerp(at[next - 1], at[next], (float(t) - when[next - 1]) / (when[next] - when[next - 1])));
    };
    const size_t first = passed(from), end = passed(until);
    cut(first, from);
    for (size_t i = first - (first > 0 && out.empty()); i < end; ++i) out.push_back(at[i]);
    cut(end, until);
    return out;
}

std::vector<Meeting> touches(std::vector<Mover> bodies, double maxTime, double room) {
    const size_t n = bodies.size();
    std::vector<Meeting> out;
    std::vector<bool> known(n * n, false);
    const auto solid = [](const Mover& m) { return m.radius > 0 && m.horizon <= 0; };
    std::vector<Vec3d> pull(n);
    double pace = pullAll(bodies, pull), t = 0;
    for (int step = 0; step < kMostAhead && t < maxTime; ++step) {
        const double dt = std::min(kStepAhead * pace, maxTime - t);
        for (size_t i = 0; i < n; ++i)
            for (size_t k = 0; k < i; ++k) {
                const Mover &a = bodies[k], &b = bodies[i];
                if (known[i * n + k] || !solid(a) || !solid(b) || (a.minor && b.minor)) continue;
                // Straight on for so short a time: |way + speed t| = close.
                const Vec3d way = b.pos - a.pos, speed = b.vel - a.vel;
                const double touch = a.radius + b.radius, close = room * touch, d = length(way);
                const double in = dot(way, speed), far = d * d - close * close, fast = dot(speed, speed), root = in * in - fast * far;
                if (in >= 0 || root < 0 || d <= (2 - room) * touch) continue;  // on their way apart, past each other, or in each other
                const double when = far > 0 ? far / (-in + std::sqrt(root)) : 0.0;
                if (when >= dt) continue;
                known[i * n + k] = true;
                out.push_back({int(k), int(i), true, t + when, std::min(d, close), std::sqrt(fast), (a.pos + b.pos) * 0.5});
            }
        pace = advance(bodies, pull, dt);
        t += dt;
    }
    std::sort(out.begin(), out.end(), [](const Meeting& a, const Meeting& b) { return a.time < b.time; });
    return out;
}

}  // namespace theia

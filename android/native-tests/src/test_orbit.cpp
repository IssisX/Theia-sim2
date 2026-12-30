// Two-body elements, trajectory prediction and impact staging.
#include <algorithm>
#include <limits>
#include <numeric>

#include "check.h"
#include "core/orbit.h"
#include "core/scenario.h"
#include "core/units.h"

using namespace theia;

TEST("orbit/Kepler elements match analytic cases") {
    const double mu = 1.02;
    for (double a : {1.5, 6.0, 40.0})
        for (double e : {0.0, 0.3, 0.9}) {
            const double rp = a * (1 - e), vp = std::sqrt(mu / a * (1 + e) / (1 - e));
            const OrbitalElements el = elementsFromState({rp, 0, 0}, {0, vp, 0}, mu);
            CHECK(el.bound);
            CHECK_NEAR(el.semiMajor / a, 1.0, 1e-9);
            CHECK_NEAR(el.eccentricity, e, 1e-9);
            CHECK_NEAR(el.periapsis / rp, 1.0, 1e-9);
            CHECK_NEAR(el.apoapsis / (a * (1 + e)), 1.0, 1e-9);
            CHECK_NEAR(el.period / (2 * kPi * std::sqrt(a * a * a / mu)), 1.0, 1e-9);
            CHECK_NEAR(el.inclinationDeg, 0.0, 1e-6);
        }
    // Hyperbola at periapsis, inclined 30 degrees.
    const double rp = 2.0, e = 1.8, vp = std::sqrt(mu * (1 + e) / rp), inc = 30 * kPi / 180;
    const OrbitalElements h = elementsFromState({rp, 0, 0}, {0, vp * std::cos(inc), vp * std::sin(inc)}, mu);
    CHECK(!h.bound);
    CHECK_NEAR(h.eccentricity, e, 1e-9);
    CHECK_NEAR(h.semiMajor, rp / (1 - e), 1e-9);
    CHECK_NEAR(h.periapsis, rp, 1e-9);
    CHECK_NEAR(h.inclinationDeg, 30.0, 1e-6);
    CHECK(std::isinf(h.period) && std::isinf(h.apoapsis));
}

TEST("orbit/integrated trajectory closes after one period") {
    const double mu = 1.0, a = 4.0, e = 0.6, rp = a * (1 - e), vp = std::sqrt(mu / a * (1 + e) / (1 - e));
    const double period = 2 * kPi * std::sqrt(a * a * a / mu);
    const TrajectoryPrediction t = predictTrajectory({rp, 0, 0}, {0, vp, 0}, mu, 0.1, period, 256);
    CHECK(!t.hits);
    CHECK_LT(length(t.contactPos - Vec3d{rp, 0, 0}), 2e-3 * a);
    CHECK_NEAR(t.closestApproach, rp, 1e-3);
    CHECK(t.path.size() <= 256);
}

TEST("orbit/two black holes in one place are not thrown out of it") {
    // Two of 4.3 million Suns a hair apart, a star next to them and one far off, for as long as the picture may have to
    // tell by itself where they are.
    for (const double off : {0.0, 0.03, 20.0}) {
        std::vector<Mover> m = {{{0, 0, 0}, {}, 1.1e6, 0, 18.25}, {{off, 0, 0}, {}, 1.1e6, 0, 18.25}, {{25, 0, 0}, {}, 0.26, 1}, {{400, 0, 0}, {0, 74, 0}, 2.6, 3.7}};
        moveOn(m, 0.4);
        std::printf("    %g apart: then at %.3f, %.3f, star at %.2f, the other at %.2f\n", off, m[0].pos.x, m[1].pos.x, length(m[2].pos), length(m[3].pos));
        for (int i : {0, 1}) CHECK(length(m[size_t(i)].pos - Vec3d{0.5 * off, 0, 0}) <= 0.5 * off + 1e-3);
        CHECK(length(m[2].pos) < 60);
        CHECK_NEAR(length(m[3].pos), 400, 2);
    }
}

TEST("orbit/staged approach reaches the requested angle and speed") {
    double worstSpeed = 0, worstAngle = 0, worstMomentum = 0;
    ScenarioBuilder builder;
    for (float ratio : {0.02f, 0.13f, 0.5f})
        for (float angle : {0.f, 15.f, 30.f, 45.f, 60.f, 75.f, 85.f})
            for (float speed : {0.8f, 0.95f, 1.0f, 1.05f, 1.5f, 2.0f, 3.0f}) {
                ImpactParams p;
                p.massRatio = ratio;
                p.angleDeg = angle;
                p.velocity = speed;
                p.particleCount = 2048;
                const Staging& s = builder.stage(p);
                CHECK(s.approach.hits);
                const double want = double(speed) * s.escapeSpeed;
                worstSpeed = std::max(worstSpeed, std::abs(s.approach.impactSpeed / want - 1.0));
                // Relative to the angle itself, with 45 degrees as the floor near head-on.
                const double err = std::abs(s.approach.impactAngleDeg - angle) / std::max(double(angle), 45.0);
                worstAngle = std::max(worstAngle, err);
                const Vec3d mom = s.target.vel * s.target.mass + s.impactor.vel * s.impactor.mass;
                const Vec3d com = s.target.pos * s.target.mass + s.impactor.pos * s.impactor.mass;
                worstMomentum = std::max({worstMomentum, length(mom), length(com)});
                CHECK(length(s.impactor.pos - s.target.pos) > 1.05 * s.contactDistance);
                CHECK(s.target.particles + s.impactor.particles == 2048);
            }
    std::printf("    worst speed error %.2e, angle error %.2e, momentum %.1e\n", worstSpeed, worstAngle, worstMomentum);
    CHECK_LT(worstSpeed, 2e-3);
    CHECK_LT(worstAngle, 2e-3);
    CHECK_LT(worstMomentum, 1e-9);
}

TEST("orbit/turning planets are flattened, still meet as asked, and bring their spin along") {
    ScenarioBuilder builder;
    ImpactParams p;
    p.particleCount = 4096;
    const Staging still = builder.stage(p);
    std::vector<ParticleInit> round, flat;
    builder.particles(round);
    p.targetSpin = 9.0f;
    p.impactorSpin = -6.0f;
    const Staging s = builder.stage(p);
    builder.particles(flat);
    CHECK_NEAR(units::hours(2.0 * kPi / s.target.spin), 24.0 / 9.0, 1e-6);
    CHECK(s.impactor.spin < 0 && s.target.flatness > 0.2 && s.target.flatness < 0.45 && s.impactor.flatness > 0.1);
    CHECK_NEAR(s.approach.impactSpeed / (double(p.velocity) * s.escapeSpeed), 1.0, 2e-3);
    CHECK_NEAR(s.approach.impactAngleDeg, p.angleDeg, 0.1);
    CHECK(s.contactDistance > still.contactDistance);

    // The particles turning about their body's center have the spin that the preview adds to that of the orbit.
    double spin[2] = {}, equator[2] = {}, pole[2] = {};
    CHECK(round.size() == flat.size());
    for (const ParticleInit& q : flat) {
        const bool theia = q.material & 2u;
        const BodyState& b = theia ? s.impactor : s.target;
        const Vec3d r = toDouble(q.pos) - b.pos;
        spin[theia] += p.totalMass / float(p.particleCount) * (r.x * r.x + r.y * r.y) * b.spin;
        equator[theia] = std::max(equator[theia], std::hypot(r.x, r.y));
        pole[theia] = std::max(pole[theia], std::abs(r.z));
        CHECK(std::isfinite(length(q.surface)));
    }
    std::printf("    spin of the particles %.4f and %.4f, of the preview %.4f and %.4f\n", spin[0], spin[1],
                s.target.angularMomentum, s.impactor.angularMomentum);
    CHECK_NEAR(spin[0] / s.target.angularMomentum, 1.0, 0.03);
    CHECK_NEAR(spin[1] / s.impactor.angularMomentum, 1.0, 0.08);
    CHECK_NEAR(1.0 - pole[0] / equator[0], s.target.flatness, 0.03);
    CHECK_NEAR(1.0 - pole[1] / equator[1], s.impactor.flatness, 0.06);
    const Vec3d orbit = cross(s.impactor.pos - s.target.pos, s.impactor.vel - s.target.vel) *
                        (s.target.mass * s.impactor.mass / (s.target.mass + s.impactor.mass));
    CHECK(orbit.z > 0);
    CHECK_NEAR(s.angularMomentum, orbit.z + s.target.angularMomentum + s.impactor.angularMomentum, 1e-9);
}

TEST("orbit/custom launch that misses reports the closest approach") {
    ImpactParams p;
    p.custom = true;
    p.customPos = {8.0f, 5.0f, 0.0f};
    p.customVel = {-0.8f, 0.0f, 0.0f};
    p.particleCount = 2048;
    ScenarioBuilder builder;
    const Staging& s = builder.stage(p);
    const double mu = s.target.mass + s.impactor.mass;
    const OrbitalElements e = elementsFromState(toDouble(p.customPos), toDouble(p.customVel), mu);
    CHECK(!s.approach.hits);
    CHECK_NEAR(s.approach.closestApproach / e.periapsis, 1.0, 2e-3);
    CHECK_NEAR(s.impactParameter, s.approach.closestApproach / s.contactDistance, 1e-9);
    CHECK(s.approach.closestApproach > s.contactDistance);

    // Dragged on top of the target: pushed out to a clear separation.
    p.customPos = {0.1f, 0.0f, 0.0f};
    const Staging& t = builder.stage(p);
    CHECK_NEAR(length(t.impactor.pos - t.target.pos), 1.35 * t.contactDistance, 1e-6);
}

TEST("orbit/bad input is clamped, including NaN and infinity") {
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (float bad : {nan, inf, -inf, -1e30f, 1e30f}) {
        ImpactParams p;
        p.angleDeg = p.velocity = p.massRatio = p.coreFraction = p.totalMass = p.coolingBoost = bad;
        p.particleCount = 0;
        const ImpactParams q = sanitized(p);
        CHECK(q.angleDeg >= kMinAngle && q.angleDeg <= kMaxAngle);
        CHECK(q.velocity >= kMinVelocity && q.velocity <= kMaxVelocity);
        CHECK(q.massRatio >= kMinMassRatio && q.massRatio <= kMaxMassRatio);
        CHECK(q.coreFraction >= kMinCoreFraction && q.coreFraction <= kMaxCoreFraction);
        CHECK(std::isfinite(q.totalMass) && std::isfinite(q.coolingBoost));
        CHECK(q.particleCount == kMinParticles);

        ImpactParams c;
        c.custom = true;
        c.particleCount = 2048;
        c.customPos = {bad, 1.0f, 0.0f};
        c.customVel = {0.0f, bad, 0.0f};
        ScenarioBuilder builder;
        const Staging& s = builder.stage(c);
        CHECK(std::isfinite(length(s.impactor.pos)) && std::isfinite(length(s.target.pos)));
        CHECK(std::isfinite(length(s.impactor.vel)) && std::isfinite(length(s.target.vel)));
        CHECK(std::isfinite(s.approach.closestApproach) && std::isfinite(s.angularMomentum));
        std::vector<ParticleInit> out;
        builder.particles(out);
        int broken = 0;
        for (const ParticleInit& i : out) broken += !std::isfinite(length(i.pos));
        CHECK(broken == 0);
    }
}

TEST("orbit/what is moved on past a black hole is not thrown anywhere, and what gets into one stays there") {
    // A star of one Sun and a hole of 100,000 that drifts. Lengths are Sun radii.
    const Vec3d drift{3, -2, 1};
    const double sun = 0.2557, heavy = 1e5 * sun, horizon = 0.4246;
    const auto pair = [&](const Vec3d& from, const Vec3d& fast) {
        return std::vector<Mover>{{{}, drift, heavy, 0, horizon}, {from, fast + drift, sun, 1}};
    };
    const auto apart = [](const std::vector<Mover>& b) { return length(b[1].pos - b[0].pos); };
    // Whatever they do to each other, the middle of all their mass goes straight on. So that is where a hole is that has them all.
    const auto middle = [](const std::vector<Mover>& b, double time) {
        Vec3d sum;
        double mass = 0;
        for (const Mover& m : b) sum += (m.pos + m.vel * time) * m.mass, mass += m.mass;
        return sum / mass;
    };
    for (const double beside : {0.0, 0.1, -0.1})
        for (const double time : {0.02, 0.11, 0.8, 1.0, 5.0}) {  // the longer, the coarser the steps, until one goes right through
            std::vector<Mover> b = pair({5, beside, 0}, {-250, 0, 0});
            const Vec3d there = middle(b, time);
            moveOn(b, time);
            CHECK(apart(b) == 0 && length(b[1].vel - b[0].vel) == 0);
            CHECK_LT(length(b[0].pos - there), 1e-6);
        }
    // Into a hole that a larger one takes in a little later.
    std::vector<Mover> three = pair({152, 0, 0}, {-180, 0, 0});
    three.push_back({{150, 0, 0}, Vec3d{-180, 0, 0} + drift, 0.1 * heavy, 0, 0.1 * horizon});
    const Vec3d there = middle(three, 1.2);
    moveOn(three, 0.2);
    CHECK(length(three[1].pos - three[2].pos) == 0 && apart(three) > 50);
    moveOn(three, 1);
    CHECK(apart(three) == 0 && length(three[2].pos - three[0].pos) == 0);
    CHECK_LT(length(three[0].pos - there), 1e-4);
    // Nobody counts for more by standing first in the list. Two that fall into a third one from both sides within one step: it has
    // both, and stays where it is. One that flies through two within one step: the first one has it. Two that are as heavy unite too.
    const auto anyOrder = [&](std::vector<Mover> scene, double time, const auto& look) {
        std::vector<size_t> order(scene.size());
        std::iota(order.begin(), order.end(), size_t(0));
        do {
            std::vector<Mover> b, sorted(scene.size());
            for (const size_t i : order) b.push_back(scene[i]);
            const Vec3d middleThen = middle(b, time);
            moveOn(b, time);
            CHECK_LT(length(middle(b, 0) - middleThen), 1e-6);
            for (size_t i = 0; i < order.size(); ++i) sorted[order[i]] = b[i];
            look(sorted);
        } while (std::next_permutation(order.begin(), order.end()));
    };
    anyOrder({{{}, {}, 60235, 0, 1}, {{-2, 1, 0}, {340, 0, 0}, 30117.5, 0, 0.5}, {{2, -1, 0}, {-340, 0, 0}, 30117.5, 0, 0.5}}, 2, [&](const std::vector<Mover>& b) {
        CHECK(apart(b) == 0 && length(b[2].pos - b[0].pos) == 0);
        CHECK_LT(length(b[0].pos), 1e-9);
    });
    anyOrder({{{}, {}, 1, 0, 1}, {{10, 0, 0}, {}, 1, 0, 1}, {{-5, 0.2, 0}, {5000, 0, 0}, 1e-6, 0.1}}, 2, [&](const std::vector<Mover>& b) {
        CHECK(length(b[2].pos - b[0].pos) == 0 && apart(b) > 5);
    });
    anyOrder({{{-3, 0.1, 0}, {}, 60235, 0, 1}, {{3, -0.1, 0}, {}, 60235, 0, 1}}, 2, [&](const std::vector<Mover>& b) { CHECK(apart(b) == 0); });
    const auto energy = [&](const std::vector<Mover>& b) { return 0.5 * dot(b[1].vel - b[0].vel, b[1].vel - b[0].vel) - heavy / apart(b); };
    for (const double beside : {5.0, 8.0, 20.0}) {
        std::vector<Mover> b = pair({15, beside, 0}, {-250, 0, 0});
        const double before = energy(b);
        moveOn(b, 0.4);
        CHECK_NEAR(energy(b) / before, 1.0, 0.03);
        moveOn(b, -0.4);
        CHECK_LT(length(b[1].pos - Vec3d{15, beside, 0}), 0.2);
    }
    // Far more turns than there are steps for the finest ones.
    std::vector<Mover> b = pair({10, 0, 0}, {0, std::sqrt(heavy / 10), 0});
    moveOn(b, 8);
    std::printf("    circling 10 radii away: %.3f after 6 turns\n", apart(b));
    CHECK_NEAR(apart(b) / 10, 1.0, 0.2);
}

// A star that swings around a black hole within minutes, and planets that circle many times in the same hours.
TEST("orbit/a way ahead is round wherever it turns, however fast that is, and each of its points has its time") {
    const double sun = units::kSunMass, earth = sun / units::kSunEarths;
    const auto body = [](Vec3d pos, Vec3d vel, double mass, double radius, double horizon = 0) {
        Mover m;
        m.pos = pos, m.vel = vel, m.mass = mass, m.radius = radius, m.horizon = horizon;
        return m;
    };
    const auto circling = [&](double r, double mass) { return body({r, 0, 0}, {0, std::sqrt(mass / r), 0}, earth, 0.01); };
    const double horizon = 4.245e-6 * 1e5;
    const std::vector<Mover> scenes[] = {{body({}, {}, 1e5 * sun, 0, horizon), body({92.83, 0, 0}, {-1.375, 7.649, 0}, sun, 1)},
                                         {body({}, {}, sun, 1), circling(2, sun), circling(4, sun)}};
    for (const std::vector<Mover>& bodies : scenes) {
        const Forecast f = forecast(bodies, 120, 240);
        double corner = 0, off = 0;
        for (size_t i = 0; i < bodies.size(); ++i) {
            CHECK(f.times[i].size() == f.paths[i].size() && std::is_sorted(f.times[i].begin(), f.times[i].end()));
            for (size_t k = 2; k < f.paths[i].size(); ++k) {
                const Vec3f was = f.paths[i][k - 1] - f.paths[i][k - 2], is = f.paths[i][k] - f.paths[i][k - 1];
                if (length(was) * length(is) > 1e-6f) corner = std::max(corner, std::acos(std::clamp(double(dot(was, is) / length(was) / length(is)), -1.0, 1.0)));
            }
            // Between the points it leads along where the body is by then.
            for (const double until : {0.31 * f.duration, 0.05 * f.duration, 0.013 * f.duration}) {
                const Vec3d there = toDouble(forecast(bodies, until, 2).paths[i].back());
                off = std::max(off, length(toDouble(f.way(i, until).back()) - there) / std::max(length(there), 1e-3));
                off = std::max(off, length(toDouble(f.way(i, f.duration, until).front()) - there) / std::max(length(there), 1e-3));
                CHECK(f.way(i, until).size() + f.way(i, f.duration, until).size() == f.paths[i].size() + 2);
                CHECK(f.way(i, until * 1.0001, until).size() >= 2);
            }
            CHECK(f.way(i, 0).size() == 1 && f.way(i, f.duration).size() == f.paths[i].size());
        }
        std::printf("    corners of %.1f degrees at most, %.2f %% beside the way\n", corner * 180 / kPi, 100 * off);
        CHECK(corner < 0.16);
        CHECK(off < 0.01);
    }
    // Once around takes a planet its year. A star that flies by never gets around.
    const Forecast years = forecast(scenes[1], 120, 240), by = forecast(scenes[0], 12, 240);
    for (size_t i : {1, 2}) CHECK_NEAR(years.around[i] / (2 * kPi * std::sqrt(std::pow(double(i) * 2, 3) / sun)), 1, 0.02);
    CHECK(by.first.b == 1 && by.around[1] > 1.2 * by.first.time);
}

TEST("orbit/all who are about to touch are told, also while others do so already") {
    const auto ball = [](const Vec3d& pos, const Vec3d& vel) { return Mover{pos, vel, 1e-6, 1}; };  // so light that all go straight
    // Two pairs, and one body that nobody meets. Told are those that come within 1.15 times the distance at which they touch.
    const auto meet = [&](double first) {
        const std::vector<Meeting> m = touches({ball({-first, 0, 0}, {1, 0, 0}), ball({-4, 50, 0}, {1, 0, 0}), ball({0, 99, 0}, {}),
                                                ball({first, 0, 0}, {-1, 0, 0}), ball({4, 50, 0}, {-1, 0, 0})}, 3, 1.15);
        for (const Meeting& x : m) std::printf("    %d and %d in %.3f, %.3f apart, at %.2f\n", x.a, x.b, x.time, x.distance, x.speed);
        return m;
    };
    const auto is = [](const Meeting& m, int a, int b, double time, double distance) {
        return m.a == a && m.b == b && m.touch && std::abs(m.time - time) < 1e-3 && std::abs(m.distance - distance) < 1e-3 && std::abs(m.speed - 2) < 1e-3;
    };
    std::vector<Meeting> m = meet(1.5);
    CHECK(m.size() == 2 && is(m[0], 0, 3, 0.35, 2.3) && is(m[1], 1, 4, 2.85, 2.3));
    m = meet(3.95);  // hardly one after the other
    CHECK(m.size() == 2 && is(m[0], 0, 3, 2.8, 2.3) && is(m[1], 1, 4, 2.85, 2.3));
    m = meet(1);  // they touch right now
    CHECK(m.size() == 2 && is(m[0], 0, 3, 0, 2) && is(m[1], 1, 4, 2.85, 2.3));
    m = meet(0.8);  // too deep in each other to be told apart
    CHECK(m.size() == 1 && is(m[0], 1, 4, 2.85, 2.3));

    // However fast they are, and not when they go apart, pass each other, or meet later than that.
    const auto two = [&](const Vec3d& from, const Vec3d& fast) { return touches({ball({}, {}), ball(from, fast)}, 3, 1.15); };
    CHECK(two({1000, 1, 0}, {-5000, 0, 0}).size() == 1 && two({1000, 2.4, 0}, {-5000, 0, 0}).empty());
    CHECK(two({2.2, 0, 0}, {1, 0, 0}).empty() && two({6, 0, 0}, {-1, 0, 0}).empty());
    // Nor what has no surface, or two that do not care about each other: planets beside stars. A star does care.
    Mover hole = ball({}, {}), minor = ball({5, 0, 0}, {-5, 0, 0});
    hole.radius = 0, hole.horizon = 0.1;
    CHECK(touches({hole, ball({5, 0, 0}, {-5, 0, 0})}, 3, 1.15).empty());
    minor.minor = true;
    Mover other = ball({}, {});
    CHECK(touches({other, minor}, 3, 1.15).size() == 1);
    other.minor = true;
    CHECK(touches({other, minor}, 3, 1.15).empty());
}

TEST("orbit/two that coast go the way that was foretold, stop short of each other, and go on from anywhere on it") {
    const Vec3d r{4, 0, 0}, v{-0.5, 0.35, 0};
    const double mu = 1, touch = 1.2;
    const TrajectoryPrediction told = predictTrajectory(r, v, mu, touch, 40, 192);
    CHECK(told.hits);
    const std::vector<Waypoint> way = coast(r, v, mu, 0, touch, 40, 0.2);
    CHECK(way.size() > 10);
    CHECK(way.front().time == 0 && length(way.front().pos - r) == 0);
    CHECK_NEAR(way.back().time, told.contactTime, 0.01);
    CHECK_NEAR(length(way.back().vel) / told.impactSpeed, 1.0, 0.005);
    double longest = 0;
    for (size_t i = 1; i < way.size(); ++i) longest = std::max(longest, way[i].time - way[i - 1].time);
    CHECK_LT(longest, 0.2 + 1e-9);

    const std::vector<Waypoint> rest = coast(way[5].pos, way[5].vel, mu, 0, touch, 40, 0.2);
    CHECK_NEAR(way[5].time + rest.back().time, way.back().time, 3e-3);
    CHECK_LT(length(rest.back().pos - way.back().pos), 3e-3);
    CHECK(coast(way.back().pos, way.back().vel, mu, 0, touch, 40, 0.2).empty());

    // Two that miss each other coast until they are closest. Two that begin on their way out come back, or never do.
    const Vec3d past{-0.5, 1.2, 0};
    const std::vector<Waypoint> miss = coast(r, past, mu, 0, touch, 40, 0.2);
    CHECK_LT(std::abs(dot(miss.back().pos, miss.back().vel)), 0.05);
    const std::vector<Waypoint> back = coast(r, v * -1.0, mu, 0, touch, 200, 0.2);
    CHECK_NEAR(length(back.back().pos), touch, 0.02);
    CHECK_NEAR(coast(r, {3, 0, 0}, mu, 0, touch, 10, 0.2).back().time, 10, 1e-9);

    // Bulges take energy and spin along: with them both stay the same, also at a slant.
    const Vec3d slant{-0.5, 0.35, 0.2};
    const double bulge = 0.1;
    auto energy = [&](const Waypoint& w) {
        const double d = length(w.pos);
        return 0.5 * dot(w.vel, w.vel) - mu / d - 0.5 * mu * bulge / (d * d * d) * (1 - 3 * w.pos.z * w.pos.z / (d * d));
    };
    const std::vector<Waypoint> flat = coast(r, slant, mu, bulge, touch, 40, 0.2);
    CHECK_NEAR(energy(flat.back()), energy(flat.front()), 1e-4);
    CHECK_NEAR(cross(flat.back().pos, flat.back().vel).z, cross(r, slant).z, 1e-6);
}

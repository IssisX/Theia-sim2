// What the bodies of a scene do about each other, and the edits that keep it.
#include <array>

#include "check.h"
#include "core/motion.h"
#include "core/units.h"

using namespace theia;

namespace {

ImpactParams sceneOf(std::vector<PlacedBody> bodies) {
    ImpactParams p;
    p.bodies = std::move(bodies);
    return p;
}

const char* nameOf(Way w) {
    switch (w) {
        case Way::ByHand: return "by hand";
        case Way::Falls: return "falls";
        case Way::Circles: return "circles";
        case Way::Passes: return "passes";
        case Way::Rests: return "rests";
    }
    return "?";
}

std::vector<Motion> motionsOf(const ImpactParams& p) { return theia::motionsOf(moversOf(p)); }

// Edits of bodies that nobody has told anything yet: they do what places and speeds tell.
bool addBody(ImpactParams& p, BodyType type) {
    std::vector<Motion> m = motionsOf(p);
    return addBody(p, type, m);
}
bool removeBody(ImpactParams& p, size_t body) {
    std::vector<Motion> m = motionsOf(p);
    return removeBody(p, body, m);
}
void weighBody(ImpactParams& p, size_t body, float mass) {
    std::vector<Motion> m = motionsOf(p);
    weighBody(p, body, mass, m);
}
void throwBody(ImpactParams& p, size_t body, const Vec3d& share) {
    std::vector<Motion> m = motionsOf(p);
    throwBody(p, body, share, m);
}
void setWay(ImpactParams& p, size_t body, Way way) {
    std::vector<Motion> m = motionsOf(p);
    setWay(p, body, way, m);
}
double apart(const ImpactParams& p, size_t a, size_t b) { return length(toDouble(p.bodies[a].pos) - toDouble(p.bodies[b].pos)); }

constexpr BodyType kPlanet = BodyType::Planet, kStar = BodyType::Star, kHole = BodyType::Hole;
constexpr float kJupiter = float(318 / units::kSunEarths);
constexpr Way kWays[] = {Way::Falls, Way::Circles, Way::Passes, Way::Rests};

}  // namespace

TEST("motion/a way is found again in places and speeds alone, whatever goes by whatever") {
    const std::vector<PlacedBody> pairs[] = {
        {{kPlanet, 1}, {kPlanet, 0.5f}}, {{kPlanet, 1}, {kPlanet, 1}}, {{kHole, kJupiter}, {kPlanet, 1}}, {{kHole, 10}, {kPlanet, 0.01f}},
        {{kStar, 1}, {kStar, 60}},       {{kHole, 1e5f}, {kStar, 1}},  {{kHole, 1e7f}, {kStar, 1}},       {{kHole, 20}, {kStar, 30}},
    };
    for (const std::vector<PlacedBody>& pair : pairs)
        for (const Way way : kWays)
            for (const float turn : {1.0f, -1.0f}) {
                ImpactParams p = sceneOf({pair[0]});
                CHECK(addBody(p, pair[1].type));
                weighBody(p, 1, pair[1].mass);
                const size_t light = pair[1].mass * (pair[1].type == kPlanet ? 1 / float(units::kSunEarths) : 1) > pair[0].mass * (pair[0].type == kPlanet ? 1 / float(units::kSunEarths) : 1) ? 0 : 1;
                throwBody(p, light, {0, turn, 0});
                setWay(p, light, way);
                const std::vector<Motion> m = motionsOf(p);
                const bool right = m[light].way == way && m[light].host == int(1 - light) && m[1 - light].host == -1;
                if (!right) std::printf("    %g and %g: %s came back as %s\n", pair[0].mass, pair[1].mass, nameOf(way), nameOf(m[light].way));
                CHECK(right);
                if (way != Way::Rests) CHECK(m[light].share.y * turn > 0);
                CHECK(sanitized(p).bodies[1].vel.x == p.bodies[1].vel.x && sanitized(p).bodies[1].pos.x == p.bodies[1].pos.x);
            }
}

TEST("motion/what falls in hits, what circles stays, what passes gets away") {
    const std::vector<PlacedBody> pairs[] = {{{kPlanet, 1}, {kPlanet, 0.5f}}, {{kStar, 1}, {kStar, 1}}, {{kHole, kJupiter}, {kPlanet, 1}}, {{kHole, 1e5f}, {kStar, 1}}};
    for (const std::vector<PlacedBody>& pair : pairs) {
        ImpactParams p = sceneOf({pair[0]});
        addBody(p, pair[1].type);
        weighBody(p, 1, pair[1].mass);
        const std::vector<Mover> start = moversOf(p);
        const double reach = start[0].horizon > 0 ? start[1].tornAt(start[0]) : start[0].radius + start[1].radius, d = apart(p, 0, 1);
        const double period = 2 * kPi * std::sqrt(d * d * d / (start[0].mass + start[1].mass));

        setWay(p, 1, Way::Falls);
        const Forecast in = forecast(moversOf(p), period, 100);
        setWay(p, 1, Way::Passes);
        const Forecast by = forecast(moversOf(p), period, 100);
        std::vector<Mover> gone = moversOf(p);
        moveOn(gone, period);
        setWay(p, 1, Way::Circles);
        double nearest = 1e9, farthest = 0;
        std::vector<Mover> round = moversOf(p);
        for (int k = 0; k < 16; ++k) {
            moveOn(round, period / 16);
            nearest = std::min(nearest, length(round[1].pos - round[0].pos));
            farthest = std::max(farthest, length(round[1].pos - round[0].pos));
        }
        std::printf("    %.3g by %.3g: falls in to %.2f of its reach, passes at %.2f and is %.1f times as far then, circles at %.3f to %.3f\n",
                    pair[0].mass, pair[1].mass, in.first.distance / reach, by.first.a < 0 ? 0.0 : by.first.distance / reach,
                    length(gone[1].pos - gone[0].pos) / d, nearest / d, farthest / d);
        CHECK(in.first.a >= 0 && in.first.touch == (start[0].horizon == 0));
        if (start[0].horizon > 0) CHECK_NEAR(in.first.distance / reach, 0.5, 0.02);
        CHECK(!by.first.touch && (by.first.a < 0 || by.first.distance > 1.5 * reach));
        CHECK(length(gone[1].pos - gone[0].pos) > 1.5 * d);
        CHECK(nearest > 0.99 * d && farthest < 1.01 * d);
    }
}

TEST("motion/two giant black holes circle, fall and pass as well as anything else") {
    for (const Way way : kWays) {
        ImpactParams p = sceneOf({{kHole, 4.3e6f}, {kHole, 3e6f, 0.3f, {500, 0, 0}}, {kStar, 1, 0.3f, {0, 1400, 0}}});
        setWay(p, 1, way);
        CHECK(motionsOf(p)[1].way == way && motionsOf(p)[1].host == 0);
        std::vector<Mover> m = moversOf(p);
        m.pop_back();
        double least = 1e30, most = 0;
        const double turn = 2 * kPi * std::sqrt(500.0 * 500 * 500 / (m[0].mass + m[1].mass));
        for (int k = 0; k < 200; ++k) {
            moveOn(m, turn / 200);
            const double d = length(m[0].pos - m[1].pos);
            least = std::min(least, d);
            most = std::max(most, d);
        }
        std::printf("    %s: between %.1f and %.1f Sun radii apart, one at %.1f\n", nameOf(way), least, most, kLastOrbit * (m[0].horizon + m[1].horizon));
        if (way == Way::Circles) CHECK(least > 495 && most < 505);
        else if (way == Way::Passes) CHECK(least > 1.5 * kLastOrbit * (m[0].horizon + m[1].horizon) && most > 900);
        else CHECK(least < kLastOrbit * (m[0].horizon + m[1].horizon));
    }
}

TEST("motion/a planet takes its moon along, and the moon goes over to who it is brought to") {
    ImpactParams p = sceneOf({{kPlanet, 1}, {kPlanet, 0.9f, 0.3f, {60, 0, 0}}, {kPlanet, 0.02f, 0.3f, {0, 6, 0}}});
    setWay(p, 2, Way::Circles);
    setWay(p, 1, Way::Circles);
    std::vector<Motion> m = motionsOf(p);
    CHECK(m[0].host == -1 && m[1].host == 0 && m[2].host == 0 && m[2].way == Way::Circles);

    // The second planet is dragged with a finger: only it moves, and it still circles.
    const Vec3d moon = toDouble(p.bodies[2].pos) - toDouble(p.bodies[0].pos);
    Vec3d frame;
    for (int k = 0; k < 10; ++k) frame += putBody(p, 1, moversOf(p)[1].pos + Vec3d{-2, 1, 0}, m);
    CHECK_NEAR(length(toDouble(p.bodies[2].pos) - toDouble(p.bodies[0].pos) - moon), 0.0, 1e-4);
    CHECK(motionsOf(p)[1].way == Way::Circles && motionsOf(p)[2].way == Way::Circles);
    CHECK_LT(length(frame), 12.0);

    // Earth is dragged: the moon goes with it, the planet that comes by stays, whatever happens to the center of mass.
    throwBody(p, 1, {-0.3, 0.9, 0});
    m = motionsOf(p);
    const Vec3d other = toDouble(p.bodies[1].pos);
    frame = putBody(p, 0, toDouble(p.bodies[0].pos) + Vec3d{0, -8, 0}, m);
    CHECK_NEAR(length(toDouble(p.bodies[2].pos) - toDouble(p.bodies[0].pos) - moon), 0.0, 1e-4);
    CHECK_NEAR(length(toDouble(p.bodies[1].pos) - other - frame), 0.0, 1e-4);

    // The moon is brought to the other planet and circles that one now.
    m = motionsOf(p);
    putBody(p, 2, toDouble(p.bodies[1].pos) + Vec3d{0, 5, 0}, m);
    m = motionsOf(p);
    CHECK(m[2].host == 1 && m[2].way == Way::Circles);

    // It cannot be put into it.
    putBody(p, 2, toDouble(p.bodies[1].pos) + Vec3d{0.1, 0, 0}, m);
    CHECK(apart(p, 1, 2) > 1.0);
    CHECK(motionsOf(p)[2].way == Way::Circles);
}

TEST("motion/what gets heavier finds others still out of its reach, and may become the one they go by") {
    ImpactParams p = sceneOf({{kHole, 1e4f}, {kStar, 1, 0.3f, {60, 0, 0}}});
    setWay(p, 1, Way::Circles);
    weighBody(p, 0, 4e6f);
    std::vector<Mover> m = moversOf(p);
    CHECK_NEAR(apart(p, 0, 1) / m[1].tornAt(m[0]), 1.3, 1e-3);
    CHECK(motionsOf(p)[1].way == Way::Circles);
    // Lighter again, it leaves the star where that is.
    const double was = apart(p, 0, 1);
    weighBody(p, 0, 1e3f);
    CHECK_NEAR(apart(p, 0, 1), was, 1e-3);

    p = sceneOf({{kStar, 5}, {kStar, 1, 0.3f, {20, 0, 0}}});
    throwBody(p, 1, {-0.4, -0.7, 0.2});
    const Vec3d before = toDouble(p.bodies[1].vel) - toDouble(p.bodies[0].vel);
    weighBody(p, 1, 5.0001f);
    std::vector<Motion> now = motionsOf(p);
    CHECK(now[1].host == -1 && now[0].host == 1 && now[0].way == Way::ByHand);
    const Vec3d after = toDouble(p.bodies[1].vel) - toDouble(p.bodies[0].vel);
    CHECK_LT(length(normalize(after) - normalize(before)), 1e-4);
}

TEST("motion/a black hole that comes along, gets heavier or is dragged nearer leaves two stars that are about to crash to each other") {
    const std::vector<PlacedBody> crash = {{kStar, 1, 0.3f, {-3, 0, 0}, {1.7f, 0.1f, 0}}, {kStar, 1, 0.3f, {3, 0, 0}, {-1.7f, -0.1f, 0}}};
    ImpactParams p = sceneOf(crash);
    const auto between = [&] { return toDouble(p.bodies[1].vel) - toDouble(p.bodies[0].vel); };
    const Vec3d was = between();
    const auto look = [&](const char* what, double most) {
        const double hit = length(cross(toDouble(p.bodies[1].pos) - toDouble(p.bodies[0].pos), normalize(between())));
        std::printf("    %s: %.2f times as fast, %.2f Sun radii off center\n", what, length(between()) / length(was), hit);
        CHECK(length(between()) > 0.2 * length(was) && length(between()) < most * length(was));
        CHECK_LT(hit, 1.0);
    };
    CHECK(addBody(p, kHole));
    look("a hole of 100,000 Suns comes along", 1.001);
    CHECK_LT(length(between() - was), 1e-4 * length(was));
    // Both fall by it as one.
    const Vec3d way = (toDouble(p.bodies[0].pos) + toDouble(p.bodies[1].pos)) * 0.5 - toDouble(p.bodies[2].pos);
    const Vec3d fast = (toDouble(p.bodies[0].vel) + toDouble(p.bodies[1].vel)) * 0.5 - toDouble(p.bodies[2].vel);
    CHECK_NEAR(length(fast) / std::sqrt(2 * moversOf(p)[2].mass / length(way)), 1.0, 0.02);
    CHECK(dot(fast, way) < 0);

    for (const float mass : {3e4f, 3e3f, 10.0f}) weighBody(p, 2, mass);
    look("it gets as light as 10 Suns", 1.001);
    std::vector<Motion> m = motionsOf(p);
    putBody(p, 2, toDouble(p.bodies[0].pos) + Vec3d{0, 12, 0}, m);
    look("it is dragged beside them", 1.001);
    weighBody(p, 2, 1e6f);
    look("it gets as heavy as a million Suns at once", 1.5);

    // A star on its way around one hole keeps to that one when a second one like it comes along.
    p = sceneOf({{kHole, 1e5f}, {kStar, 1, 0.3f, {92, 0, 0}, {-1.4f, 7.6f, 0}}});
    const Vec3d around = between();
    CHECK(addBody(p, kHole));
    CHECK_LT(length(between() - around), 1e-4 * length(around));
}

TEST("motion/two stars keep doing what they do about each other while a black hole comes along, is dragged and weighed, and goes") {
    // Two that are about to crash, far faster than they would fall, and two that dance around each other.
    const std::vector<PlacedBody> pairs[] = {{{kStar, 1, 0.3f, {-3, 0, 0}, {1.7f, 0.1f, 0}}, {kStar, 1, 0.3f, {3, 0, 0}, {-1.7f, -0.1f, 0}}},
                                             {{kStar, 1.2f, 0.3f, {-1.5f, 0, 0}, {0, -0.13f, 0.02f}}, {kStar, 0.9f, 0.3f, {2, 0, 0}, {0, 0.17f, 0}}}};
    for (const std::vector<PlacedBody>& pair : pairs) {
        ImpactParams p = sceneOf(pair);
        std::vector<Motion> m = motionsOf(p);
        const Way way = m[1].way;
        const auto off = [&](const char* what) {
            const Vec3d speed = toDouble(pair[1].vel) - toDouble(pair[0].vel), now = toDouble(p.bodies[1].vel) - toDouble(p.bodies[0].vel);
            const Vec3d place = toDouble(pair[1].pos) - toDouble(pair[0].pos), here = toDouble(p.bodies[1].pos) - toDouble(p.bodies[0].pos);
            std::printf("    %s: %.5f of their speed and %.5f of their distance off\n", what, length(now - speed) / length(speed), length(here - place) / length(place));
            CHECK_LT(length(now - speed), 1e-4 * length(speed));
            CHECK_LT(length(here - place), 1e-4 * length(place));
            CHECK(m[1].host == 0 && m[1].way == way);
        };
        CHECK(addBody(p, kHole, m));
        off("a hole of 100,000 Suns came along");
        // Both fall by it as one.
        const Vec3d to = (moversOf(p)[0].pos * double(pair[0].mass) + moversOf(p)[1].pos * double(pair[1].mass)) / double(pair[0].mass + pair[1].mass) - moversOf(p)[2].pos;
        CHECK(m[0].host == 2 && m[0].way == Way::Falls);
        CHECK(length(to) > 80 && length(to) < 110);
        // Each of them is held harder by the hole than by the other one. Yet a nudge takes none away, only a drag to far off does.
        const auto dragged = [&](double far) {
            ImpactParams q = p;
            std::vector<Motion> n = m;
            const std::vector<Mover> at = moversOf(p);
            putBody(q, 1, at[0].pos + (at[1].pos - at[0].pos) * far, n);
            return n[1].host;
        };
        CHECK(m[1].rival > 1);
        CHECK(dragged(1.01) == 0 && dragged(0.9) == 0 && dragged(1.7) == 0 && dragged(4) == 2);
        for (float mass = 1e5f; mass > 12; mass *= 0.8f) weighBody(p, 2, mass, m);
        off("it got as light as 12 Suns, bit by bit");
        const std::vector<Motion> before = m;
        for (int k = 0; k < 20; ++k) m = before, putBody(p, 2, moversOf(p)[2].pos * 0.9, m);
        off("it was dragged near them");
        weighBody(p, 2, 1e6f, m);
        off("it got as heavy as a million Suns at once");
        CHECK(removeBody(p, 2, m));
        off("it is gone");
    }

    // A star on its way around one hole keeps to that one when a second one like it comes along.
    ImpactParams p = sceneOf({{kHole, 1e5f}, {kStar, 1, 0.3f, {92, 0, 0}, {-1.4f, 7.6f, 0}}});
    const auto around = [&] { return toDouble(p.bodies[1].vel) - toDouble(p.bodies[0].vel); };
    const Vec3d was = around();
    CHECK(addBody(p, kHole));
    CHECK_LT(length(around() - was), 1e-4 * length(was));
}

TEST("motion/what is dragged past others that go by the same star, inward or outward, still circles it, and so do they") {
    // For one turn, from how near to how far over what it is now. A pair within its way pulls it back and forth.
    const auto looksRound = [](const char* what, const ImpactParams& p, const std::vector<Motion>& m) {
        for (size_t i = 0; i < m.size(); ++i) {
            if (m[i].way != Way::Circles || m[i].host < 0) continue;
            const size_t host = size_t(m[i].host);
            const double d = apart(p, i, host);
            double least = d, most = d;
            std::vector<Mover> go = moversOf(p);
            for (int k = 0; k < 200; ++k) {
                moveOn(go, 2 * kPi * d / m[i].circle / 200);
                const double now = length(go[i].pos - go[host].pos);
                least = std::min(least, now);
                most = std::max(most, now);
            }
            std::printf("    %s: body %zu, %.1f from %zu, gets %.2f times as near and %.2f times as far\n", what, i + 1, d, host + 1, least / d, most / d);
            CHECK(least > 0.9 * d && most < 1.3 * d);
        }
    };
    const PlacedBody sun{kStar, 1};
    const struct { const char* what; std::vector<PlacedBody> bodies; size_t body; double to; } cases[] = {
        {"the outer one of three stars, right beside the first", {sun, {kStar, 1, 0.3f, {20, 0, 0}}, {kStar, 1, 0.3f, {-80, 0, 0}}}, 2, -4},
        {"one of a close pair, out past the third", {sun, {kStar, 1, 0.3f, {4, 0, 0}}, {kStar, 0.9f, 0.3f, {-20, 0, 0}}}, 1, 80},
        {"one of a close pair, out past a planet", {sun, {kStar, 0.8f, 0.3f, {4, 0, 0}}, {kPlanet, 1, 0.3f, {-20, 0, 0}}}, 1, 80},
        {"a planet, from outside a pair to one of the two", {sun, {kStar, 0.8f, 0.3f, {20, 0, 0}}, {kPlanet, 1, 0.3f, {-80, 0, 0}}}, 2, -4}};
    for (const auto& c : cases) {
        ImpactParams p = sceneOf(c.bodies);
        std::vector<Motion> m = motionsOf(p);
        for (const size_t i : {size_t(1), size_t(2)}) setWay(p, i, Way::Circles, m);
        looksRound("before", p, m);
        putBody(p, c.body, moversOf(p)[0].pos + Vec3d{c.to, 0, 0}, m);
        CHECK(m[1].host == 0 && m[2].host == 0);
        looksRound(c.what, p, m);
    }
    // A planet far around two stars that are about to meet. One of them is dragged away: the planet comes along, the other star does not.
    ImpactParams p = sceneOf({sun, {kStar, 0.9f, 0.3f, {8, 0, 0}}, {kPlanet, 1, 0.3f, {0, 40, 0}}});
    std::vector<Motion> m = motionsOf(p);
    setWay(p, 1, Way::Rests, m);
    setWay(p, 2, Way::Circles, m);
    putBody(p, 0, moversOf(p)[0].pos + Vec3d{-300, 0, 0}, m);
    CHECK(m[1].host == 0 && m[2].host == 0 && apart(p, 0, 1) > 300);
    CHECK_NEAR(apart(p, 0, 2), 40, 1e-3);
    looksRound("the star that it goes by is dragged away from the other one", p, m);
}

TEST("motion/a star that is put beside another one goes by that one, also when both are as heavy") {
    // Wherever each of three equal stars stands in the list: the second goes by the first, and is dragged to 3 beside the third.
    for (const auto& [first, second, third] : {std::array<size_t, 3>{0, 1, 2}, {0, 2, 1}, {1, 2, 0}, {2, 1, 0}}) {
        ImpactParams p = sceneOf({{kStar, 1}, {kStar, 1}, {kStar, 1}});
        p.bodies[second].pos = {4, 0, 0};
        p.bodies[third].pos = {20, 0, 0};
        std::vector<Motion> m = motionsOf(p);
        const auto pair = [&](size_t a, size_t b) { return m[a].host == int(b) || m[b].host == int(a); };
        CHECK(pair(first, second));
        const auto to = [&](double x) { putBody(p, second, moversOf(p)[first].pos + Vec3d{x, 0, 0}, m); };
        to(4.2);
        CHECK(pair(first, second));
        to(17);
        CHECK(pair(second, third));
        CHECK_NEAR(apart(p, second, third), 3, 1e-3);
    }
    // Only what the finger has moved goes over. But what is told to circle can do that only where it is: about the star that was
    // put beside it, or from far out about the other two as one.
    ImpactParams p = sceneOf({{kStar, 2}, {kStar, 1, 0.3f, {40, 0, 0}}, {kPlanet, 1, 0.3f, {48, 0, 0}}});
    std::vector<Motion> m = motionsOf(p);
    CHECK(m[1].host == 0 && m[2].host == 1);
    putBody(p, 0, moversOf(p)[1].pos + Vec3d{12, 0, 0}, m);
    CHECK(m[1].host == 0 && m[2].host == 1);
    setWay(p, 2, Way::Circles, m);
    CHECK(m[2].host == 0 && m[2].way == Way::Circles);
    p = sceneOf({{kStar, 2}, {kStar, 1, 0.3f, {40, 0, 0}}, {kPlanet, 1, 0.3f, {48, 0, 0}}});
    m = motionsOf(p);
    setWay(p, 2, Way::Circles, m);
    putBody(p, 2, moversOf(p)[1].pos + Vec3d{160, 0, 0}, m);
    CHECK(m[1].host == 0 && m[2].host == 0 && m[2].way == Way::Circles);
}

TEST("motion/what has come along comes nearer when it is made lighter, until a finger puts something elsewhere, and nothing jumps") {
    // A star, two that dance around each other, one that falls by a giant hole, two planets. To each of them comes a black hole.
    const std::vector<PlacedBody> scenes[] = {{{kStar, 1}},
                                              {{kStar, 1}, {kStar, 1, 0.3f, {3.386f, 0, 0}, {-0.0553f, 0.2744f, 0}}},
                                              {{kHole, 1e7f}, {kStar, 1, 0.3f, {430.9f, 0, 0}, {-110.8f, 38.5f, 0}}},
                                              {{kPlanet, 1}, {kPlanet, 0.5f, 0.3f, {8, 0, 0}, {0, 0.4f, 0}}}};
    for (const std::vector<PlacedBody>& scene : scenes) {
        ImpactParams p = sceneOf(scene);
        std::vector<Motion> m = motionsOf(p);
        CHECK(addBody(p, kHole, m));
        const size_t hole = scene.size();
        const auto weighed = [&](double x) {
            ImpactParams q = p;
            std::vector<Motion> n = m;
            weighBody(q, hole, float(std::exp(x)), n);
            return q;
        };
        const double from = std::log(kLightestHole), to = std::log(p.stars() ? kHeaviestHole : kHeaviestNearPlanets), step = (to - from) / 1000;
        ImpactParams last = weighed(from);
        double jump = 0, late = 0;
        for (double x = from; x < to; x += step) {
            const ImpactParams q = weighed(x);
            const bool light = std::exp(x) < p.bodies[hole].mass;
            for (size_t i = 0; i < hole; ++i)
                for (size_t k = i + 1; k <= hole; ++k) {
                    jump = std::max(jump, std::abs(std::log(apart(q, i, k) / apart(last, i, k))));
                    if (light && k < hole) CHECK_NEAR(apart(q, i, k) / apart(p, i, k), 1, 0.01);
                }
            last = q;
            if (!light) continue;
            const Forecast then = forecast(moversOf(q), 60, 200);
            late = std::max(late, then.first.a < 0 ? 1e9 : units::hours(then.first.time));
        }
        std::printf("    a mass %.1f %% bigger moves nothing by more than %.1f %%, with a light hole the first two meet after %.1f hours at most\n", 100 * step, 100 * jump, late);
        CHECK_LT(jump, 1.3 * step);
        CHECK_LT(late, 6);

        // Once a finger has arranged the scene all stays where it was put.
        putBody(p, 0, moversOf(p)[0].pos * 1.02, m);
        const double was = apart(p, 0, hole);
        weighBody(p, hole, 0.001f * p.bodies[hole].mass, m);
        CHECK_NEAR(apart(p, 0, hole), was, 1e-4 * was);
    }
}

TEST("motion/what went by a body that is taken away goes on about whoever that went by, but nothing flies apart") {
    // A giant hole, two stars that circle it, and by the first of them a planet that circles it and one that flies by it fast.
    ImpactParams p = sceneOf({{kHole, 1e6f}, {kStar, 1, 0.3f, {400, 0, 0}}, {kPlanet, 1, 0.3f, {402, 0, 0}}, {kPlanet, 1, 0.3f, {400, 3, 0}}, {kStar, 1, 0.3f, {-500, 0, 0}}});
    setWay(p, 1, Way::Circles);
    setWay(p, 4, Way::Circles);
    std::vector<Motion> m = motionsOf(p);
    setWay(p, 2, Way::Circles, m);
    throwBody(p, 3, {4, 0, 0}, m);
    CHECK(m[1].host == 0 && m[4].host == 0);
    CHECK(m[2].host == 1 && m[2].way == Way::Circles && m[3].host == 1 && m[3].way == Way::ByHand);
    const auto between = [&](size_t a, size_t b) { return toDouble(p.bodies[a].vel) - toDouble(p.bodies[b].vel); };
    const Vec3d by = between(3, 0), other = between(4, 0);
    CHECK(removeBody(p, 1, m));
    CHECK(m[1].host == 0 && m[1].way == Way::Circles && m[2].host == 0 && m[2].way == Way::ByHand && m[3].host == 0 && m[3].way == Way::Circles);
    CHECK_LT(length(between(2, 0) - by), 1e-3 * length(by));
    CHECK_LT(length(between(3, 0) - other), 1e-4 * length(other));

    // Without the hole in the middle a ring of stars goes by its heaviest one, and does not fly apart.
    p = sceneOf({{kHole, 1e6f}});
    for (int k = 0; k < 5; ++k) {
        const float turn = 1.2566f * float(k);
        p.bodies.push_back({kStar, k == 3 ? 2.0f : 1.0f, 0.3f, {500 * std::cos(turn), 500 * std::sin(turn), 0}, {-16 * std::sin(turn), 16 * std::cos(turn), 0}});
    }
    m = motionsOf(p);
    CHECK(removeBody(p, 0, m));
    for (size_t k = 0; k < 5; ++k) {
        CHECK(m[k].host == (k == 3 ? -1 : 3));
        CHECK_LT(length(toDouble(p.bodies[k].vel)), 0.1);
    }
}

TEST("motion/scenes grow and shrink without two bodies in one place") {
    Prng random(7);
    int most = 0;
    for (int scene = 0; scene < 60; ++scene) {
        ImpactParams p;
        CHECK(addBody(p, scene % 2 ? kStar : kPlanet));
        const auto look = [&] {
            const ImpactParams clean = sanitized(p);
            CHECK(clean.bodies.size() == p.bodies.size());
            const std::vector<Mover> m = moversOf(p);
            for (size_t i = 0; i < m.size(); ++i) {
                CHECK(std::isfinite(length(m[i].pos)) && std::isfinite(length(m[i].vel)));
                CHECK(length(toDouble(clean.bodies[i].pos) - toDouble(p.bodies[i].pos)) == 0 && length(toDouble(clean.bodies[i].vel) - toDouble(p.bodies[i].vel)) == 0);
                for (size_t k = 0; k < i; ++k)
                    if ((m[i].horizon == 0) == (m[k].horizon == 0))
                        CHECK(length(m[i].pos - m[k].pos) > 1.04 * (m[i].radius + m[k].radius + kLastOrbit * (m[i].horizon + m[k].horizon)));
            }
        };
        for (int k = 0; k < 30; ++k) {
            const size_t n = p.bodies.size(), which = std::min(size_t(random.uniform() * double(n)), n - 1);
            const double what = random.uniform();
            if (what < 0.4) addBody(p, BodyType(int(random.uniform() * 2.999)));
            else if (what < 0.5) removeBody(p, which);
            else if (what < 0.7) weighBody(p, which, float(std::pow(10.0, random.uniform() * 14 - 6)));
            else if (what < 0.8) setWay(p, which, kWays[int(random.uniform() * 3.999)]);
            else if (what < 0.9) throwBody(p, which, {random.uniform() * 4 - 2, random.uniform() * 4 - 2, random.uniform() - 0.5});
            else {
                std::vector<Motion> m = motionsOf(p);
                putBody(p, which, {random.uniform() * 400 - 200, random.uniform() * 400 - 200, 0}, m);
            }
            look();
            most = std::max(most, int(p.bodies.size()));
        }
        CHECK(p.scene());
    }
    CHECK(most == int(kMostBodies));
}

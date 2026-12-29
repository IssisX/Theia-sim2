// The scene builder: what a finger on the picture does to the bodies of a scene.
#include <array>

#include "check.h"
#include "core/camera.h"
#include "core/units.h"
#include "engine/bench.h"

using namespace theia;

namespace {

constexpr float kDp = 2.5f, kWide = 1200, kHigh = 1000;
constexpr BodyType kPlanet = BodyType::Planet, kStar = BodyType::Star, kHole = BodyType::Hole;

// `pitch`: how steeply it looks down on the plane of the orbits.
CameraMatrices look(double distance, double pitch = 0.6, const Vec3d& at = {}) {
    Camera c;
    c.setViewport(kWide, kHigh);
    c.jumpTo({at, distance, -1.1, pitch});
    for (int i = 0; i < 100; ++i) c.update(0.05);
    return c.matrices();
}

struct Point { float x = 0, y = 0; };

Point seen(const CameraMatrices& m, const Vec3f& at) {
    Point p;
    float depth;
    CHECK(m.project(at, p.x, p.y, depth));
    return p;
}

float between(const Point& a, const Point& b) { return std::hypot(a.x - b.x, a.y - b.y); }

Course courseOf(const ImpactParams& p, size_t body) { return courseOf(moversOf(p), motionsOf(p), body); }

// A planet with a moon, and another planet that falls toward them.
ImpactParams threeWorlds() {
    ImpactParams p;
    p.bodies = {{kPlanet, 1}, {kPlanet, 0.05f}, {kPlanet, 0.5f}};
    p.bodies[1].pos = {3, 0, 0};
    p.bodies[2].pos = {-6, 9, 0};
    setWay(p, 1, Way::Circles);
    setWay(p, 2, Way::Falls);
    return p;
}

struct Hand {
    Bench& bench;
    ImpactParams& p;
    CameraMatrices m;
    // From one point of the picture to another, as the engine passes it on. How far all went meanwhile.
    Vec3d drag(const Point& from, const Point& to, int steps = 8) {
        Vec3d shift;
        CHECK(bench.down(m, kDp, p, from.x, from.y));
        for (int k = 1; k <= steps; ++k) {
            const float t = float(k) / float(steps);
            const std::optional<Vec3d> s = bench.move(m, kDp, p, from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t);
            CHECK(s.has_value());
            if (!s) break;
            shift += *s;
            // The camera goes along, so that the rest of the scene does not move on the screen.
            m = moved(m, *s);
        }
        bench.up(false, false);
        return shift;
    }
    static CameraMatrices moved(CameraMatrices m, const Vec3d& by) {
        m.eye += toFloat(by);
        m.view = m.view * translate(toFloat(by) * -1.0f);
        m.viewProj = m.viewProj * translate(toFloat(by) * -1.0f);
        return m;
    }
    static Mat4 translate(const Vec3f& by) {
        Mat4 t = Mat4::identity();
        t.m[12] = by.x, t.m[13] = by.y, t.m[14] = by.z;
        return t;
    }
};

Motion motionOf(const ImpactParams& p, size_t body) { return motionsOf(p)[body]; }

}  // namespace

TEST("bench/a body stays under the finger that drags it, does what it did, and what circles it comes along") {
    for (const double pitch : {1.4, 0.6, 0.02, -0.6}) {
        ImpactParams p = threeWorlds();
        Bench bench;
        bench.open = true;
        Hand hand{bench, p, look(60, pitch)};
        for (const size_t body : {size_t(2), size_t(0), size_t(1)}) {
            const Point before = seen(hand.m, p.bodies[body].pos), other = seen(hand.m, p.bodies[body == 2 ? 0 : 2].pos);
            const Vec3d moon = toDouble(p.bodies[1].pos) - toDouble(p.bodies[0].pos);
            const float z = p.bodies[body].pos.z;
            const Point from{before.x + 7, before.y - 4}, to{from.x + 90, from.y - 60};
            hand.drag(from, to);
            CHECK(bench.chosen == int(body));
            CHECK(between(seen(hand.m, p.bodies[body].pos), {before.x + 90, before.y - 60}) < 1.0f);
            CHECK(between(seen(hand.m, p.bodies[body == 2 ? 0 : 2].pos), other) < 1.0f);  // the rest of the picture stands still
            if (std::abs(pitch) > 0.1) CHECK(std::abs(p.bodies[body].pos.z - z) < 1e-3f);
            if (body != 1) CHECK(length(toDouble(p.bodies[1].pos) - toDouble(p.bodies[0].pos) - moon) < 1e-4);
            CHECK(motionOf(p, 1).way == Way::Circles && motionOf(p, 1).host == 0);
            CHECK(motionOf(p, 2).way == Way::Falls && motionOf(p, 2).host == 0);
        }
    }
}

TEST("bench/the arrow throws a body where it points, and holds on to a circle and to rest") {
    ImpactParams p = threeWorlds();
    Bench bench;
    bench.open = true;
    const CameraMatrices m = look(60, 0.9);
    CHECK(!bench.arrow(m, kDp, p));  // nobody is chosen
    bench.chosen = 0;
    CHECK(!bench.arrow(m, kDp, p));  // all others go by the heaviest
    bench.chosen = 2;
    Hand hand{bench, p, m};
    const std::optional<Bench::Arrow> before = bench.arrow(m, kDp, p);
    CHECK(before && before->way == Way::Falls);
    const Vec3d at = toDouble(p.bodies[2].pos), place = at - toDouble(p.bodies[0].pos);

    // Straight away from the others, as far as it will go. It stays where it is.
    const Course c = courseOf(p, 2);
    hand.drag(seen(m, before->tip), seen(m, toFloat(at + c.out * 50.0)));
    CHECK(bench.chosen == 2);
    CHECK_NEAR(motionOf(p, 2).share.x, 3.0, 0.02);
    CHECK(std::abs(motionOf(p, 2).share.y) < 0.02);
    CHECK(length(toDouble(p.bodies[2].pos) - toDouble(p.bodies[0].pos) - place) < 1e-4);

    // Nearly the speed of a circle, and nearly the right way: that is what is meant.
    const auto pulled = [&](double along, double out) {
        const std::optional<Bench::Arrow> a = bench.arrow(m, kDp, p);
        const std::optional<Bench::Arrow> circle = [&] {
            ImpactParams round = p;
            setWay(round, 2, Way::Circles);
            return bench.arrow(m, kDp, round);
        }();
        const Vec3d root = toDouble(p.bodies[2].pos), full = toDouble(circle->tip - circle->from);
        const double gap = length(toDouble(circle->from) - root);
        const Vec3d share = courseOf(p, 2).along * along + courseOf(p, 2).out * out;
        hand.drag(seen(m, a->tip), seen(m, toFloat(root + share * length(full) + normalize(share) * gap)));
        return motionOf(p, 2);
    };
    CHECK(pulled(1.05, 0.03).way == Way::Circles);
    const Motion off = pulled(1.4, 0.3);
    CHECK(off.way == Way::ByHand);
    CHECK_NEAR(off.share.y, 1.4, 0.02);
    CHECK_NEAR(off.share.x, 0.3, 0.02);
    CHECK(pulled(-0.97, 0.0).share.y < -0.99);  // the other way around
    CHECK(pulled(0.05, 0.02).way == Way::Rests);
    // Even then there is an arrow to take hold of.
    const std::optional<Bench::Arrow> rest = bench.arrow(m, kDp, p);
    CHECK(rest && rest->speed < 1e-6);
    CHECK(between(seen(m, rest->tip), seen(m, p.bodies[2].pos)) > 12 * kDp);
    CHECK(pulled(1.0, 0.0).way == Way::Circles);
}

TEST("bench/a tap chooses the body that is meant, or tells that it was beside all of them") {
    ImpactParams p;
    p.bodies = {{kHole, 100}, {kStar, 1}, {kStar, 0.2f}};
    p.bodies[1].pos = {20, 0, 0};
    p.bodies[2].pos = {24, 0, 0};
    Bench bench;
    bench.open = true;
    const CameraMatrices m = look(120, 0.9);
    const auto tap = [&](const Point& at, bool turns) {
        CHECK(bench.down(m, kDp, p, at.x, at.y) != turns);
        bench.up(true, true);
        return bench.chosen;
    };
    const Point hole = seen(m, p.bodies[0].pos), big = seen(m, p.bodies[1].pos), small = seen(m, p.bodies[2].pos);
    CHECK(between(big, small) < 40 * kDp);  // both are under one finger
    CHECK(tap({hole.x + 20 * kDp, hole.y}, false) == 0);
    CHECK(tap({small.x + 3, small.y}, false) == 2);
    CHECK(tap({big.x - 3, big.y}, false) == 1);
    CHECK(bench.taps == 0);
    CHECK(tap({hole.x, hole.y + 200}, true) == 1);  // beside all: the choice stays
    CHECK(bench.taps == 1);
    CHECK(!bench.down(m, kDp, p, hole.x, hole.y + 200));
    CHECK(!bench.move(m, kDp, p, hole.x, hole.y + 300));
    bench.up(false, false);  // that turned the view
    CHECK(bench.taps == 1 && bench.chosen == 1);
    CHECK(bench.down(m, kDp, p, hole.x, hole.y));
    bench.up(false, false);  // a second finger came to pinch
    CHECK(bench.taps == 1 && bench.chosen == 1);
    CHECK(bench.down(m, kDp, p, hole.x, hole.y));
    bench.up(true, false);  // a long press
    CHECK(bench.taps == 1 && bench.chosen == 0);

    // One that fills the picture can be chosen, but the finger on it turns the view.
    const CameraMatrices close = look(5, 0.9, {20, 0, 0});
    const Point at = seen(close, p.bodies[1].pos);
    bench.chosen = -1;
    CHECK(!bench.down(close, kDp, p, at.x, at.y));
    CHECK(!bench.move(close, kDp, p, at.x + 200, at.y));
    CHECK(bench.chosen == -1);
    bench.up(false, false);
    CHECK(!bench.down(close, kDp, p, at.x, at.y));
    bench.up(true, true);
    CHECK(bench.chosen == 1);
}

TEST("bench/what the bodies were told goes with the scene wherever it is kept, though places and speeds do not tell it any more") {
    // Two stars that dance around each other, and by them a black hole that would tear them apart.
    ImpactParams p;
    p.bodies = {{kStar, 1}, {kStar, 1, 0.3f, {3.386f, 0, 0}, {-0.0553f, 0.2744f, 0}}};
    const Vec3d dance = toDouble(p.bodies[1].vel);
    const auto dances = [&] { return length(toDouble(p.bodies[1].vel) - toDouble(p.bodies[0].vel) - dance) < 1e-4 * length(dance); };
    Bench bench;
    bench.open = true;
    CHECK(addBody(p, kHole));
    CHECK(motionsOf(moversOf(p))[1].host == 2);  // that is how it looks
    CHECK(motionOf(p, 1).host == 0 && motionOf(p, 0).host == 2 && dances());
    const ImpactParams own = p;
    bench.chosen = 2;
    for (float mass = 5e4f; mass > 5; mass *= 0.5f) bench.weigh(p, mass);
    CHECK(motionOf(p, 1).host == 0 && dances());

    // Another scene comes in between, or the app is closed. It comes back as the numbers of its bodies, in a bench that knows nothing.
    p = threeWorlds();
    bench.chosen = 2;
    bench.weigh(p, 0.7f);
    p = own;
    bench.chosen = 2;
    bench.weigh(p, 2e4f);
    CHECK(motionOf(p, 1).host == 0 && dances());
    Bench other;
    other.open = true;
    other.chosen = 2;
    p = own;
    other.weigh(p, 2e4f);
    CHECK(motionOf(p, 1).host == 0 && dances());
    // Without them it is as if someone had just put them there. So it is with numbers that cannot be: around in a ring, or of too many.
    const auto anew = [&](const std::array<uint32_t, 3>& told) {
        ImpactParams q = own;
        for (size_t i = 0; i < 3; ++i) q.bodies[i].told = told[i];
        const std::vector<Motion> is = motionsOf(q), looks = motionsOf(moversOf(own));
        for (size_t i = 0; i < 3; ++i)
            if (is[i].host != looks[i].host || is[i].way != looks[i].way) return false;
        return true;
    };
    const uint32_t first = own.bodies[0].told, second = own.bodies[1].told, third = own.bodies[2].told;
    CHECK(!anew({first, second, third}));
    CHECK(anew({0, 0, 0}) && anew({0, second, third}) && anew({first, second, 0}) && anew({first, first, first}) && anew({second, second, second}));
    CHECK(anew({third, third, third}) && anew({first, second, 4000000000u}) && anew({first, 8, third}));
    p = own;

    const CameraMatrices m = look(400, 0.9);
    Hand hand{bench, p, m};
    const Point at = seen(m, p.bodies[2].pos), stars = seen(m, p.bodies[0].pos);
    hand.drag(at, {0.5f * (at.x + stars.x), 0.5f * (at.y + stars.y)});
    CHECK(bench.chosen == 2 && motionOf(p, 1).host == 0 && dances());
    bench.chosen = 1;
    const std::optional<Bench::Arrow> arrow = bench.arrow(m, kDp, p);
    CHECK(arrow && arrow->way == Way::ByHand);
    CHECK_NEAR(arrow->speed, length(dance), 1e-3 * length(dance));
    setWay(p, 1, Way::Circles);
    CHECK(motionOf(p, 1).host == 0 && motionOf(p, 1).way == Way::Circles && !dances());
    CHECK(removeBody(p, 2) && p.bodies.size() == 2 && motionOf(p, 1).host == 0);
    CHECK(removeBody(p, 1) && !removeBody(p, 0) && p.bodies.size() == 1);
}

TEST("bench/a star that is dragged out of a crowd or taken away leaves the others as they are, whichever way the finger goes") {
    // Six stars that drift past each other. The last one goes by the fourth, but does not circle it.
    ImpactParams crowd;
    crowd.bodies = {{kStar, 1.6f}, {kStar, 1}, {kStar, 0.7f}, {kStar, 1.2f}, {kStar, 0.5f}, {kStar, 0.8f}};
    const Vec3f at[] = {{0, 0, 0}, {4.7f, 0.8f, 0.6f}, {-1.8f, 5, -0.5f}, {-5.5f, -1, 0.3f}, {2.3f, -4.8f, -0.8f}, {-3.9f, -5.6f, 0.7f}};
    const Vec3f fast[] = {{0, 0, 0}, {0, 0.12f, 0}, {-0.12f, 0, 0}, {0, -0.12f, 0}, {0.12f, 0, 0}, {0.1f, -0.1f, 0}};
    for (size_t i = 0; i < 6; ++i) crowd.bodies[i].pos = at[i], crowd.bodies[i].vel = fast[i];
    const auto speed = [](const ImpactParams& p, size_t i) { return toDouble(p.bodies[i].vel) - toDouble(p.bodies[0].vel); };
    ImpactParams last;
    for (const int steps : {1, 7, 60}) {
        ImpactParams p = crowd;
        Bench bench;
        bench.open = true;
        CHECK(motionOf(p, 5).host == 3 && motionOf(p, 5).way == Way::ByHand && motionOf(p, 3).host == 0);
        CameraMatrices m = look(150, 0.9);
        const Point from = seen(m, p.bodies[3].pos);
        CHECK(bench.down(m, kDp, p, from.x, from.y));
        for (int k = 1; k <= steps; ++k) {  // right across the others in circles, and at the end to where it goes in one step as well
            const float t = float(k) / float(steps), turn = 6.2832f * 3 * t, wide = 300 * (1 - t);
            const std::optional<Vec3d> shift = bench.move(m, kDp, p, from.x - 330 * t + wide * std::sin(turn), from.y + 40 * t + wide * (1 - std::cos(turn)));
            CHECK(shift.has_value());
            if (shift) m = Hand::moved(m, *shift);
        }
        bench.up(false, false);
        const double far = length(toDouble(p.bodies[3].pos) - toDouble(p.bodies[5].pos));
        double off = 0;
        for (const size_t i : {1, 2, 4, 5}) off = std::max(off, length(speed(p, i) - speed(crowd, i)) / length(speed(crowd, i)));
        std::printf("    in %d steps to %.1f from the one that went by it, which goes by %d now; the speeds of the others are off by %.1e\n", steps, far, motionOf(p, 5).host, off);
        CHECK(far > 25 && motionOf(p, 5).host != 3 && motionOf(p, 5).way == Way::ByHand);
        CHECK_LT(off, 1e-3);
        for (size_t i = 0; i < 6 && !last.bodies.empty(); ++i) {
            CHECK_LT(length(p.bodies[i].pos - last.bodies[i].pos), 0.02f);
            CHECK_LT(length(p.bodies[i].vel - last.bodies[i].vel), 1e-3f);
        }
        last = p;
    }
    // Taken away it leaves them alone just as well.
    ImpactParams p = crowd;
    CHECK(removeBody(p, 3) && motionOf(p, 4).host == 0);
    for (const size_t i : {1, 2, 4, 5}) CHECK_LT(length(speed(p, i - (i > 3)) - speed(crowd, i)), 1e-3 * length(speed(crowd, i)));
}

TEST("bench/the slider of a mass goes back the way it came, from wherever a finger has put the bodies") {
    // Two giant holes that circle each other and a star that comes in, all of them pushed far apart on the way.
    ImpactParams p;
    p.bodies = {{kHole, 4.3e6f, 0.3f, {-190, 0, 0}, {0, -40.82f, 0}}, {kHole, 4.3e6f, 0.3f, {190, 0, 0}, {0, 40.82f, 0}}, {kStar, 10, 0.3f, {-430, -330, 30}, {33, 33, 0}}};
    Bench bench;
    bench.open = true;
    const auto slides = [&](int body) {
        bench.chosen = body;
        const std::vector<Mover> was = moversOf(p);
        const std::vector<Motion> told = motionsOf(p);
        const double mass = p.bodies[size_t(body)].mass, far = length(was[1].pos - was[0].pos);
        Vec3d shift;
        double most = 0;
        for (int k = 0; k <= 90; ++k) {  // up to the heaviest, down to the lightest and back
            const double to = k < 30 ? kHeaviestHole : k < 60 ? 1 : mass, from = k < 30 ? mass : k < 60 ? kHeaviestHole : 1;
            shift += bench.weigh(p, float(from * std::pow(to / from, (k % 30) / 30.0)));
            most = std::max(most, length(toDouble(p.bodies[1].pos) - toDouble(p.bodies[0].pos)) / far);
        }
        shift += bench.weigh(p, float(mass));
        const std::vector<Mover> now = moversOf(p);
        double off = 0;
        for (size_t i = 0; i < now.size(); ++i) {
            off = std::max({off, length(now[i].pos - was[i].pos) / far, length(now[i].vel - was[i].vel) / 40});
            CHECK(motionOf(p, i).host == told[i].host && motionOf(p, i).way == told[i].way);
        }
        std::printf("    body %d: the holes up to %.2f times as far apart, %.1e of that off at the end, the picture by %.1e\n", body, most, off, length(shift) / far);
        CHECK_LT(off, 1e-4);
        CHECK_LT(length(shift), 1e-4 * far);
        return most;
    };
    CHECK(slides(0) > 1.05);
    CHECK(addBody(p, kHole));
    slides(3);
    const CameraMatrices m = look(1500, 0.9);
    Hand hand{bench, p, m};
    const Point at = seen(m, p.bodies[3].pos);
    const Vec3f before = p.bodies[3].pos;
    hand.drag(at, {at.x + 60, at.y - 40});
    CHECK(length(p.bodies[3].pos - before) > 20);
    slides(3);
}

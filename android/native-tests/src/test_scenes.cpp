// Scenes of stars, planets and black holes: what happens in them, how it is told, and that it can be taken back and kept.
#include <unistd.h>

#include <atomic>
#include <cmath>
#include <filesystem>

#include "check.h"
#include "core/bodies.h"
#include "core/run_file.h"
#include "core/scenario.h"
#include "core/snapshot.h"
#include "core/star.h"
#include "core/units.h"
#include "engine/engine.h"
#include "engine/scene.h"
#include "shared/hole.h"

using namespace theia;

namespace {

constexpr uint32_t kParticles = 4096;
constexpr double kSun = 0.255699;  // the mass of the Sun in the units of stars, where its radius is one

// An engine whose window is taken away after the first picture: from then on physics alone, as fast as it goes.
class Unseen {
public:
    Engine engine;
    double now = 1;
    bool ok = false;

    explicit Unseen(std::vector<PlacedBody> bodies = {}, bool measuredRock = false, bool shockEngine = false) : engine(options()) {
        ok = engine.init({VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME}, true);
        if (!ok) std::printf("    %s\n", engine.error().c_str());
        CHECK(ok);
        if (!ok) return;
        const VkInstance instance = engine.device().instance();
        const auto create = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(vkGetInstanceProcAddr(instance, "vkCreateHeadlessSurfaceEXT"));
        const VkHeadlessSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
        VkSurfaceKHR window = VK_NULL_HANDLE;
        CHECK(create(instance, &ci, nullptr, &window) == VK_SUCCESS);
        engine.setWorlds(false);  // their maps take a while, and nobody will see them
        engine.attachSurface(window, 64, 48, 1.0f);
        step();
        engine.detachSurface();
        ImpactParams p;
        p.particleCount = kParticles;
        p.measuredRock = measuredRock;
        p.shockEngine = shockEngine;
        p.bodies = std::move(bodies);
        engine.post([=](Engine& e) {
            e.setBackground(true);
            if (p.scene()) e.setParams(p);
        });
        step();
    }
    // Starts the run. What is told of its first moment, and what was told before it.
    Published begin() {
        engine.post([](Engine& e) { e.start(); });
        for (int i = 0; i < 20000 && engine.recorder().size() == 0; ++i) step();
        CHECK(engine.recorder().size() > 0);
        engine.waitForAnalysis();
        step();
        return engine.published();
    }
    static Engine::Options options() {
        Engine::Options o;
        o.validation = true;
        o.autoParticles = kParticles;
        return o;
    }
    void step() { engine.frame(now += 0.11); }  // so that every one tells how things stand
    double hours() const { return units::hours(engine.recorder().endTime()); }
    bool runTo(double end) {
        engine.post([](Engine& e) { e.resume(); });
        for (int i = 0; i < 100000 && hours() < end; ++i) step();
        engine.waitForAnalysis();
        step();
        return hours() >= end;
    }
    Telemetry telemetry() const { return engine.published().telemetry; }
    double swallowed() const {
        double sum = 0;
        for (const gpu::Hole& h : engine.liveState().hole) sum += double(h.swallowed);
        return sum;
    }
    void tell(const char* what) const {
        const Telemetry t = telemetry();
        std::printf("    %s at %.2f h: whole %.1f %%, swallowed %.1f %%, leaving %.1f %%, energy off %.3f %%, spin %.3f %%, hottest %.3g K\n", what,
                    t.endHours, t.outcome.wholePercent, t.outcome.swallowedPercent, t.outcome.escapingPercent, t.energyDriftPct, t.angularMomentumDriftPct, t.outcome.peakTempK);
    }
    void done() { CHECK(engine.device().validationErrors() == 0); }
};

PlacedBody star(float suns, Vec3f pos = {}, Vec3f vel = {}) { return {BodyType::Star, suns, 0.3f, pos, vel}; }
PlacedBody planet(float earths, Vec3f pos = {}, Vec3f vel = {}) { return {BodyType::Planet, earths, 0.3f, pos, vel}; }
PlacedBody hole(float suns, Vec3f pos = {}, Vec3f vel = {}) { return {BodyType::Hole, suns, 0.3f, pos, vel}; }

double radiusOf(const Published& p, uint32_t id) {
    for (const Clump& c : p.bodies)
        if (c.id == id) return c.radius;
    return 0;
}

// Two recordings of the same run: how many moments they share, and how far apart their particles are at most, root of the mean square.
std::pair<size_t, double> compared(const Recorder& a, const Recorder& b) {
    constexpr float rhoScale = 256;  // of every scene with a star or a hole, see gpu_types.h
    size_t moments = 0;
    double most = 0;
    for (size_t i = 0; i < a.size(); ++i)
        for (size_t k = 0; k < b.size(); ++k) {
            if (a[i].time != b[k].time) continue;
            ++moments;
            ParticleFrame f[2];
            decodeSnapshot({a[i].words.get(), size_t(kParticles) * SNAPSHOT_WORDS}, f[0], rhoScale);
            decodeSnapshot({b[k].words.get(), size_t(kParticles) * SNAPSHOT_WORDS}, f[1], rhoScale);
            double sum = 0;
            for (size_t n = 0; n < kParticles; ++n) {
                const Vec3d off = toDouble(f[0].pos[n]) - toDouble(f[1].pos[n]);
                sum += dot(off, off);
            }
            most = std::max(most, std::sqrt(sum / kParticles));
        }
    return {moments, most};
}

}  // namespace

TEST("scenes/a star stays as it was built, at rest and in flight") {
    double radius[2] = {}, hottest[2] = {};
    for (int flying : {0, 1}) {
        // A second star far off, or the middle of all matter would fly along and nothing would move.
        std::vector<PlacedBody> bodies = {star(1)};
        if (flying) bodies = {star(1, {-20, 0, 0}, {0.8f, 0.6f, 0}), star(1, {20, 0, 0}, {-0.8f, -0.6f, 0})};
        Unseen v(bodies);
        if (!v.ok) return;
        const Published before = v.begin();
        CHECK(v.runTo(1.6));
        const Published after = v.engine.published();
        v.tell(flying ? "in flight" : "at rest");
        CHECK(after.telemetry.outcome.wholePercent > 99.5);
        CHECK_LT(std::abs(after.telemetry.energyDriftPct), 0.3);
        radius[flying] = radiusOf(after, 1);
        hottest[flying] = after.telemetry.outcome.peakTempK;
        const double was = radiusOf(before, 1);
        std::printf("    radius %.1f, was %.1f Earth radii, the Sun has 109.2\n", radius[flying], was);
        CHECK_NEAR(radius[flying] / was, 1.0, 0.05);
        CHECK_NEAR(was, 109.2, 4.0);
        v.done();
    }
    CHECK_NEAR(radius[1] / radius[0], 1.0, 0.03);
    CHECK_NEAR(hottest[1] / hottest[0], 1.0, 0.1);
    CHECK(hottest[0] > 9e6 && hottest[0] < 17e6);  // 15.7 million K in the middle of the Sun, which has fused some of its hydrogen
}

TEST("scenes/the lightest star beside giants holds together, however few particles it is made of") {
    // Built with an error in the energy, stars of few particles fell into a point.
    double least = 1e9, most = 0;
    for (uint32_t count = kFewestEach; count < 700; count += 1 + count / 12)
        for (float suns : {0.1f, 0.2f, 0.35f, 0.6f, 1.0f, 2.0f, 5.0f, 14.0f, 30.0f, 60.0f}) {
            const double mass = suns * kSun;
            const Star made = makeStar(mass, count, kSoftening * usualSpacing(mass / count, true), count);
            float densest = 0, farthest = 0;
            for (const ParticleInit& q : made.particles) {
                CHECK(q.u > 0 && q.u < 1e3f && q.foundRho > 0);
                densest = std::max(densest, q.foundRho);
                farthest = std::max(farthest, length(q.pos));
            }
            CHECK(made.particles.size() == count && farthest < made.radius);
            least = std::min(least, densest / made.centralDensity);
            most = std::max(most, densest / made.centralDensity);
        }
    std::printf("    the densest particle has %.2f to %.2f of the density in the middle of such a star\n", least, most);
    CHECK(least > 0.1 && most < 1);
    // All particles weigh the same, so it takes many for the lightest to be a body at all. Nobody pays for that with its weight.
    std::vector<PlacedBody> suns, earths;
    for (int k = 0; k < 7; ++k) suns.push_back(star(kHeaviestStar, {100.0f * float(k), 0, 0})), earths.push_back(planet(kHeaviestPlanet, {20.0f * float(k), 0, 0}));
    suns.push_back(star(kLightestStar, {0, 100, 0})), earths.push_back(planet(kLightestPlanet, {0, 20, 0}));
    for (const std::vector<PlacedBody>& bodies : {suns, earths, {star(1), star(1, {10, 0, 0})}, {star(5), star(5, {90, 0, 0}), star(0.1f, {0, 90, 0})}}) {
        ImpactParams p;
        p.bodies = bodies;
        const uint32_t n = p.particleCount = fewestFor(p);
        ScenarioBuilder builder;
        const Staging staged = builder.stage(p);
        const double each = staged.mass / n;
        uint32_t sum = 0, fewest = n;
        double off = 0;
        for (size_t k = 0; k < bodies.size(); ++k) {
            const uint32_t count = staged.bodies[k].particles;
            sum += count;
            fewest = std::min(fewest, count);
            off = std::max(off, std::abs(count * each / massOf(bodies[k], p.unit()) - 1));
        }
        std::printf("    %zu bodies: %u particles, the lightest has %u, weights off by %.2f %% at most\n", bodies.size(), n, fewest, 100 * off);
        CHECK(sum == n && n >= kMinParticles && fewest >= (n < kMaxParticles ? kFewestEach : kFewestEach - 3));
        CHECK_LT(off, 0.5 / kFewestEach + 1e-3);
    }
    // With too few asked for there are more. It is still there after an hour, no wider and no narrower.
    Unseen v({star(5, {-90, 0, 0}), star(5, {90, 0, 0}), star(0.1f, {0, 0, 200})});
    if (!v.ok) return;
    const Published before = v.begin();
    CHECK(before.telemetry.particles > kParticles && before.params.particleCount == kParticles);
    CHECK(v.runTo(1));
    const Published after = v.engine.published();
    v.tell("the giants and the dwarf");
    std::printf("    %u particles, radius of the dwarf %.1f, was %.1f Earth radii\n", after.telemetry.particles, radiusOf(after, 3), radiusOf(before, 3));
    CHECK(after.bodies.size() == 3 && after.telemetry.outcome.wholePercent > 99);
    CHECK_NEAR(radiusOf(after, 3) / radiusOf(before, 3), 1.0, 0.2);
    CHECK_LT(std::abs(after.telemetry.energyDriftPct), 0.1);
    v.done();
}

TEST("scenes/two holes that unite late are measured against what they had at play") {
    // The planet falls first. When the holes meet they have far more energy than anything had at the start.
    Unseen v({hole(1e-3f), hole(1e-3f, {0, 30, 0}), planet(1, {8, 0, 0})});
    if (!v.ok) return;
    v.begin();
    CHECK(v.runTo(0.5));
    v.tell("the planet has fallen");
    CHECK(v.telemetry().outcome.swallowedPercent > 10 && v.engine.published().bodies.size() >= 2);
    CHECK_LT(std::abs(v.telemetry().energyDriftPct), 1);
    CHECK(v.runTo(1.9));
    v.tell("the holes have united");
    int holes = 0;
    for (const gpu::Hole& h : v.engine.liveState().hole) holes += h.horizon > 0;
    CHECK(holes == 1);
    CHECK_LT(std::abs(v.telemetry().energyDriftPct), 1);
    v.done();
}

TEST("scenes/what rock radiates right before a hole takes it stays in the books") {
    // Such a hole weighs little more than the planet that it flies through, and heats what falls into it to a glow.
    Unseen v({planet(2, {-3, 0, 0}, {1.9f, 0.1f, 0}), hole(1e-5f, {3, 0, 0}, {-1.1f, 0, 0})});
    if (!v.ok) return;
    v.begin();
    CHECK(v.runTo(0.9));
    v.tell("the hole has come out again");
    CHECK(v.telemetry().outcome.swallowedPercent > 3 && v.telemetry().outcome.swallowedPercent < 50);
    CHECK_LT(std::abs(v.telemetry().energyDriftPct), 1.5);
    v.done();
}

TEST("scenes/two planets that crash into each other right before a hole keep the books closed") {
    // All of it falls in at the deepest place, and there each step changes its speed the most.
    Unseen v({hole(9.551e-4f), planet(1, {14, 0, 0}), planet(1, {-14, 0, 0})});
    if (!v.ok) return;
    v.begin();
    CHECK(v.runTo(0.95));
    v.tell("both have fallen in");
    CHECK(v.telemetry().outcome.swallowedPercent > 95);
    CHECK_LT(std::abs(v.telemetry().energyDriftPct), 1);
    v.done();
}

TEST("scenes/a star that is much faster than a black hole could make it does not fly through the hole") {
    // At more than half the speed of light it needs less than one long step from here to there.
    Unseen v({hole(1000), star(1, {-60, 0, 0}, {200, 0, 0})});
    if (!v.ok) return;
    v.begin();
    CHECK(v.runTo(0.2));
    v.tell("it should be past the hole");
    CHECK(v.telemetry().outcome.swallowedPercent > 90);
    CHECK_LT(std::abs(v.telemetry().energyDriftPct), 0.1);
    v.done();

    // The lightest hole there can be is lost in the width of a single particle, which weighs hundreds of times as much. It goes
    // right through, and steps short enough to catch it would be shorter than the shortest there are.
    Unseen w({hole(1e-6f), star(1, {-10, 0, 0}, {200, 0, 0})});
    if (!w.ok) return;
    w.begin();
    float least = 1;
    w.engine.post([](Engine& e) { e.resume(); });
    for (int i = 0; i < 2000 && w.hours() < 0.15; ++i) {
        w.step();
        least = std::min(least, w.engine.liveState().dt);
    }
    CHECK(w.runTo(0.15));
    w.tell("the lightest one went through");
    std::printf("    the shortest step was %.3g of code time\n", double(least));
    CHECK(w.telemetry().outcome.swallowedPercent == 0 && w.telemetry().outcome.wholePercent > 99);
    CHECK_LT(std::abs(w.telemetry().energyDriftPct), 0.5);
    CHECK(least > 4e-5f);
    w.done();
}

TEST("scenes/a giant black hole takes a star whole, keeps the books, and gives it back when time runs back") {
    const std::vector<PlacedBody> bodies = {hole(1e7f), star(1, {430.89f, 0, 0}, {-110.78f, 38.51f, 0})};
    Unseen v(bodies);
    if (!v.ok) return;
    Engine& e = v.engine;
    v.begin();
    CHECK(v.runTo(0.3));
    const double early = v.hours();
    CHECK(v.telemetry().outcome.swallowedPercent == 0 && v.telemetry().outcome.wholePercent > 99);
    CHECK(v.runTo(0.75));
    v.tell("swallowed");
    const gpu::SimState s = e.liveState();
    const Published p = e.published();
    CHECK(p.telemetry.outcome.swallowedPercent > 99.9 && s.living == 0);
    CHECK_NEAR(v.swallowed() / kSun, 1.0, 1e-3);
    CHECK(p.bodies.size() == 1 && p.bodies[0].kind == ClumpKind::Hole);
    CHECK_LT(std::abs(p.telemetry.energyDriftPct), 0.3);
    // It has taken over what the star was moving with. All in all nothing moves.
    const gpu::Hole& h = s.hole[0];
    const double push = std::hypot(h.vx, h.vy, h.vz) * (double(h.mass) + h.swallowed) / (kSun * std::hypot(110.78, 38.51));
    std::printf("    the hole moves with %.4f of what the star brought along\n", push);
    CHECK_LT(push, 0.01);

    // Back to before, and on from there.
    const size_t moments = e.recorder().size();
    e.post([=](Engine& g) { g.scrubTo(early); g.branchHere(); });
    v.step();
    v.step();
    CHECK(v.hours() < early + 0.05 && e.recorder().size() < moments && v.swallowed() == 0);
    CHECK(v.telemetry().outcome.swallowedPercent == 0);
    CHECK(v.runTo(0.75));
    CHECK_NEAR(v.swallowed() / kSun, 1.0, 1e-3);
    CHECK(e.liveState().living == 0);
    v.done();
}

TEST("scenes/two black holes that meet are one from then on, and the books stay closed") {
    // One after the other: head-on, around each other, and a small one that a giant takes. A star looks on from far away.
    struct { PlacedBody a, b; double far, end; } tries[] = {
        {hole(4.3e6f, {-250, 0, 0}, {30, 0, 0}), hole(4.3e6f, {250, 0, 0}, {-30, 0, 0}), 900, 1.2},
        {hole(4.3e6f, {-150, 0, 0}, {0, -30, 0}), hole(4.3e6f, {150, 0, 0}, {0, 30, 0}), 900, 1.4},
        {hole(4.3e6f), hole(1e3f, {200, 0, 0}, {-60, 25, 0}), 700, 0.7},
    };
    for (const auto& t : tries) {
        Unseen v({t.a, t.b, star(1, {0, float(t.far), 0}, {40, 0, 0})});
        if (!v.ok) return;
        v.begin();
        const double both = double(v.engine.liveState().hole[0].mass) + v.engine.liveState().hole[1].mass;
        CHECK(v.runTo(t.end));
        v.tell("one");
        const gpu::SimState s = v.engine.liveState();
        const gpu::Hole &one = s.hole[0].mass > 0 ? s.hole[0] : s.hole[1], &gone = s.hole[0].mass > 0 ? s.hole[1] : s.hole[0];
        CHECK(one.mass > 0 && gone.mass == 0 && gone.horizon == 0);
        CHECK_NEAR((double(one.mass) + one.swallowed) / both, 1.0, 1e-6);
        CHECK_NEAR(double(one.horizon) / horizonOf(both, units::Unit{units::kStarLength}), 1.0, 1e-5);
        CHECK_LT(std::hypot(one.vx, one.vy, one.vz), 0.05);  // all in all nothing moves
        const Published p = v.engine.published();
        CHECK_LT(std::abs(p.telemetry.energyDriftPct), 1.0);
        CHECK_LT(std::abs(p.telemetry.angularMomentumDriftPct), 0.1);
        CHECK(p.bodies.size() == 2 && p.bodies[0].kind == ClumpKind::Hole && p.bodies[1].kind == ClumpKind::Star);
        // It is the one thing that happens, and it is marked where and when it does.
        const std::vector<ImpactEvent>& marks = v.engine.bookmarks();
        CHECK(marks.size() == 1 && marks[0].type == ImpactEvent::Type::PeakImpact);
        if (!marks.empty()) std::printf("    after %.3f h, at %.1f Sun radii from the middle\n", units::hours(marks[0].time), length(marks[0].position));
        v.done();
    }
    // They are never in one place to begin with.
    ImpactParams p;
    p.particleCount = kParticles;
    p.bodies = {hole(4.3e6f), hole(1e3f), hole(20), star(1, {500, 0, 0})};
    ScenarioBuilder builder;
    const Staging& s = builder.stage(p);
    for (size_t i = 0; i < 3; ++i)
        for (size_t k = 0; k < i; ++k) CHECK(length(s.bodies[i].pos - s.bodies[k].pos) > 3 * (s.bodies[i].radius + s.bodies[k].radius));
}

TEST("scenes/a star is torn inside the ring and stays whole outside of it, when and where the forecast says") {
    struct { float vx, vy, x; bool torn; double end; } tries[] = {
        // Around a hole of 100,000 Suns, which tears the Sun within 46.4 of its radii: past it at a third of that, and at 1.6 times that.
        {-21.77f, 9.34f, 92.83f, true, 1.5}, {-10.42f, 21.24f, 92.83f, false, 1.9}};
    for (const auto& t : tries) {
        Unseen v({hole(1e5f), star(1, {t.x, 0, 0}, {t.vx, t.vy, 0})});
        if (!v.ok) return;
        const Published::Encounter told = v.begin().encounter;
        CHECK(told.a == 1 && told.b == 2 && !told.touch);
        CHECK_NEAR(told.torn / units::kStarLength, 46.42, 0.5);
        CHECK((told.distance < told.torn) == t.torn);
        CHECK(v.runTo(t.end));
        const Published p = v.engine.published();
        v.tell(t.torn ? "inside" : "outside");
        // The way of the star's middle, at the moment when it was closest.
        const std::vector<ImpactEvent>& marks = v.engine.bookmarks();
        CHECK(marks.size() == 1 && marks[0].type == ImpactEvent::Type::Flyby);
        if (marks.empty()) continue;
        std::printf("    closest after %.3f h, told %.3f h, at %.1f Sun radii, told %.1f, of %.1f\n", units::hours(marks[0].time), told.hours,
                    length(marks[0].position), told.distance / units::kStarLength, told.torn / units::kStarLength);
        CHECK_NEAR(units::hours(marks[0].time), told.hours, 0.06);
        if (!t.torn) CHECK_NEAR(length(marks[0].position) * units::kStarLength / told.distance, 1.0, 0.03);
        if (t.torn) CHECK(p.telemetry.outcome.wholePercent < 30 && p.telemetry.outcome.escapingPercent > 33);  // a part of the stream still holds together
        else CHECK(p.telemetry.outcome.wholePercent > 98);
        CHECK(p.telemetry.outcome.swallowedPercent < 1);
        CHECK_LT(std::abs(p.telemetry.energyDriftPct), 0.3);
        CHECK_LT(std::abs(p.telemetry.angularMomentumDriftPct), 0.1);
        v.done();
    }
}

TEST("scenes/two stars that hit each other head-on far faster than they would fall are blown to bits") {
    Unseen v({star(1, {-1.9f, 0, 0}, {1.65f, 0, 0}), star(1, {1.9f, 0, 0}, {-1.65f, 0, 0})});
    if (!v.ok) return;
    const Published::Encounter told = v.begin().encounter;
    CHECK(told.touch);
    CHECK(v.runTo(0.95));
    v.tell("two stars");
    const Published p = v.engine.published();
    const std::vector<ImpactEvent>& marks = v.engine.bookmarks();
    CHECK(marks.size() == 1 && marks[0].type == ImpactEvent::Type::PeakImpact);
    if (!marks.empty()) {
        std::printf("    touched after %.3f h by the forecast, at %.3g mph, and it was the hardest at %.3f h\n", told.hours, told.speedKms * 2236.94, units::hours(marks[0].time));
        CHECK(units::hours(marks[0].time) > told.hours && units::hours(marks[0].time) < told.hours + 0.3);
        CHECK_NEAR(marks[0].massLunar * units::kLunarMass / kSun, 1.0, 0.01);  // of the lighter one
    }
    std::printf("    hottest of all %.3g K\n", p.result.peakTempK);
    CHECK(p.result.peakTempK > 3e7);
    CHECK_LT(std::abs(p.telemetry.energyDriftPct), 0.5);
    v.done();
}

TEST("scenes/two stars that fall into each other are one star in the end") {
    Unseen v({star(1, {-1.15f, 0, 0}, {0.34f, 0, 0}), star(1, {1.15f, 0, 0}, {-0.34f, 0, 0})});
    if (!v.ok) return;
    CHECK(v.begin().bodies.size() == 2);
    CHECK(v.runTo(2.0));
    v.tell("two stars");
    const Published p = v.engine.published();
    for (const Clump& c : p.bodies) std::printf("    body %u of kind %d, %.3f Suns\n", c.id, int(c.kind), c.mass / units::kSunEarths);
    CHECK(p.bodies.size() == 1 && p.bodies[0].kind == ClumpKind::Star && p.bodies[0].id == 1);
    if (!p.bodies.empty()) CHECK(p.bodies[0].mass / (2 * units::kSunEarths) > 0.85);
    CHECK(p.telemetry.outcome.wholePercent > 85 && p.telemetry.outcome.escapingPercent < 12);
    CHECK_LT(std::abs(p.telemetry.energyDriftPct), 0.5);
    v.done();
}

TEST("scenes/a small black hole draws Earth out, with either kind of rock") {
    for (bool measured : {false, true}) {
        Unseen v({hole(9.551e-4f), planet(1, {14.1f, 0, 0}, {-5.825f, 3.363f, 0})}, measured);
        if (!v.ok) return;
        const Published before = v.begin();
        CHECK(before.encounter.a == 1 && before.encounter.b == 2 && !before.encounter.touch);
        CHECK_NEAR(before.encounter.torn, 7.05, 0.15);  // Earth radii
        CHECK(before.bodies.size() == 2 && bodyName(before.bodies[1].kind, before.ordinals[1]) == "EARTH");
        CHECK(v.runTo(0.75));
        v.tell(measured ? "measured rock" : "simple rock");
        const Published p = v.engine.published();
        CHECK(p.telemetry.outcome.wholePercent < 60 && p.telemetry.outcome.escapingPercent > 10);
        CHECK(p.telemetry.outcome.swallowedPercent < 1);
        CHECK_LT(std::abs(p.telemetry.energyDriftPct), 0.2);
        CHECK(v.engine.bookmarks().size() == 1);
        v.done();
    }
}

TEST("scenes/a black hole swallows a planet, whatever its rock is and however shocks are calculated") {
    for (int k : {0, 1, 2}) {
        // Ten Suns tear Earth from 149 of its radii on and take in what comes closer than 6.9. Its middle passes at 4.5.
        Unseen v({hole(10), planet(1, {308.5f, 0, 0}, {-145.81f, 18.01f, 0})}, k == 1, k == 2);
        if (!v.ok) return;
        const Published before = v.begin();
        CHECK(before.telemetry.outcome.swallowedPercent == 0 && before.telemetry.outcome.wholePercent > 99);
        CHECK(v.runTo(0.85));
        const char* names[] = {"simple rock", "measured rock", "shock engine"};
        v.tell(names[k]);
        const Published p = v.engine.published();
        CHECK(p.telemetry.outcome.swallowedPercent > 20);
        CHECK_NEAR(v.swallowed(), p.telemetry.outcome.swallowedPercent / 100, 2e-3);  // of one Earth
        CHECK_LT(std::abs(p.telemetry.energyDriftPct), 0.5);
        CHECK_LT(std::abs(p.telemetry.angularMomentumDriftPct), 0.5);
        CHECK(!p.bodies.empty() && p.bodies[0].kind == ClumpKind::Hole);
        v.done();
    }
}

TEST("scenes/a run goes on from a branch and out of a file as the one that never stopped") {
    const std::vector<PlacedBody> bodies = {hole(1e5f), star(1, {60, 0, 0}, {-28.0f, 6.0f, 0})};
    Unseen v(bodies);
    if (!v.ok) return;
    Engine& e = v.engine;
    v.begin();
    CHECK(v.runTo(0.35));
    SavedRun run;
    e.post([&](Engine& g) { g.pause(); run = g.capture(); });
    v.step();
    const std::string path = (std::filesystem::temp_directory_path() / ("theia-scenes-test-" + std::to_string(getpid()) + ".run")).string();
    std::atomic<float> progress;
    CHECK(writeRun(path, std::move(run), progress) == RunFile::Ok);
    const double saved = v.hours();
    CHECK(v.runTo(1.1));
    v.tell("never stopped");

    SavedRun read;
    CHECK(readRun(path, read) == RunFile::Ok);
    std::filesystem::remove(path);
    CHECK(read.params.bodies.size() == 2 && read.params.bodies[0].type == BodyType::Hole && read.params.bodies[1].vel.x == -28.0f);
    Unseen other;
    if (!other.ok) return;
    other.engine.post([&](Engine& g) { g.open(std::move(read)); });
    other.step();
    CHECK(other.engine.mode() == RunMode::Paused && std::abs(other.hours() - saved) < 1e-6);
    CHECK(other.runTo(1.1));
    other.tell("out of a file");
    const auto [moments, apart] = compared(e.recorder(), other.engine.recorder());
    // Each records at a beat of its own after that, so how many moments they share is up to chance. Those before it are the same.
    std::printf("    %zu moments compared, %.4f Sun radii apart at most\n", moments, apart);
    CHECK(moments > 10);
    CHECK_LT(apart, 0.05);
    CHECK_NEAR(v.swallowed() / kSun, other.swallowed() / kSun, 1e-3);

    // From a moment that was only recorded, places and speeds are a little rounded. What becomes of it is the same.
    const Outcome was = v.telemetry().outcome;
    e.post([](Engine& g) { g.scrubTo(0.2); g.branchHere(); });
    v.step();
    CHECK(v.runTo(1.1));
    v.tell("branched");
    const Outcome is = v.telemetry().outcome;
    CHECK_NEAR(is.wholePercent, was.wholePercent, 3);
    CHECK_NEAR(is.escapingPercent, was.escapingPercent, 3);
    CHECK_NEAR(is.swallowedPercent, was.swallowedPercent, 1);
    v.done();
    other.done();
}

TEST("scenes/a planet beside a star goes its way as a heavy point, until a black hole has it") {
    // One around the Sun at twice its radius, in 7.9 hours, and one that falls right into a small black hole far out.
    const double away = 2, turn = 2 * kPi * std::sqrt(away * away * away / kSun);
    const std::vector<PlacedBody> bodies = {star(1), planet(1, {float(away), 0, 0}, {0, float(std::sqrt(kSun / away)), 0}),
                                            planet(5, {-60, 3, 0}, {0, 0, 0}), hole(3, {-60, 0, 0})};
    Unseen v(bodies);
    if (!v.ok) return;
    Engine& e = v.engine;
    CHECK(v.begin().bodies.size() == 4);
    const auto find = [&](const std::string& name) -> const Clump* {
        const std::vector<Clump>& all = e.recorder().back().clumps;
        const std::vector<uint32_t> ordinals = bodyOrdinals(all, e.staging());
        for (size_t i = 0; i < all.size(); ++i)
            if (bodyName(all[i].kind, ordinals[i]) == name) return &all[i];
        return nullptr;
    };
    CHECK(find("EARTH") && find("PLANET") && find("STAR") && find("BLACK HOLE"));
    const double weighed = double(e.liveState().hole[2].mass);
    double off = 0;
    for (double t = 0.05; t < 0.36; t += 0.05) {
        CHECK(v.runTo(units::hours(t * turn)));
        const Clump *earth = find("EARTH"), *sun = find("STAR");
        CHECK(earth && sun);
        if (!earth || !sun) return;
        const double turned = 2 * kPi * e.recorder().endTime() / turn;
        off = std::max(off, length(earth->pos - sun->pos - Vec3d{std::cos(turned), std::sin(turned), 0} * away) / away);
    }
    v.tell("after a third of a turn");
    std::printf("    at most %.3f %% beside the way that Kepler told\n", 100 * off);
    CHECK_LT(off, 0.01);
    CHECK_LT(std::abs(v.telemetry().energyDriftPct), 0.5);

    // The other one was torn first, then swallowed, and what it weighed is with the hole. Nothing of the star is.
    CHECK(!find("PLANET") && !find("CLUMP-1") && e.published().bodies.size() == 3);
    size_t torn = 0;
    for (size_t i = 0; i < e.recorder().size(); ++i)
        for (const Clump& c : e.recorder()[i].clumps) torn += c.kind == ClumpKind::Clump;
    CHECK(torn > 0 && e.bookmarks().size() == 1 && e.bookmarks()[0].type == ImpactEvent::Type::Flyby);
    const gpu::SimState s = e.liveState();
    CHECK_NEAR((double(s.hole[2].mass) / weighed - 1) * 3 * units::kSunEarths, 5, 0.3);
    CHECK(s.hole[1].mass == 0 && s.living == kParticles && v.telemetry().outcome.swallowedPercent == 0);
    v.done();
}

TEST("scenes/a star stops a planet that falls into it and takes over its speed, its spin and its heat") {
    // The heaviest planet into the lightest star, one that is almost as fast as light, and one that flies by.
    const struct { const char* what; float suns; PlacedBody planet; double pace, end; bool stays; } cases[] = {
        {"heavy", 0.1f, planet(8, {1, 0.05f, 0}, {-3, 0, 0}), 0.02, 0.12, false},
        {"fast", 1, planet(1, {5, 0.2f, 0}, {-340, 0, 0}), 0.002, 0.03, false},
        {"past it", 1, planet(1, {2, 1.4f, 0}, {-3, 0, 0}), 0.1, 0.3, true},
    };
    for (const auto& c : cases) {
        Unseen v({star(c.suns), c.planet});
        if (!v.ok) return;
        Engine& e = v.engine;
        CHECK(v.begin().bodies.size() == 2);
        const gpu::SimState was = e.liveState();
        const gpu::Hole& p = was.hole[0];
        const Vec3d way{p.x, p.y, p.z}, speed{p.vx, p.vy, p.vz};
        e.post([&](Engine& g) { g.setSpeed(float(c.pace)); });
        CHECK(v.runTo(c.end));
        const gpu::SimState is = e.liveState();
        const gpu::Hole& h = is.hole[0];
        // What the sums over everything are off by, as shares of what the planet alone brought along.
        const double push = length(Vec3d{is.momX - was.momX, is.momY - was.momY, is.momZ - was.momZ}) / (p.mass * length(speed));
        const double spin = length(Vec3d{is.angX - was.angX, is.angY - was.angY, is.angZ - was.angZ}) / (p.mass * length(cross(way, speed)));
        const double left = length(Vec3d{h.vx, h.vy, h.vz}) / length(speed), drift = v.telemetry().energyDriftPct;
        std::printf("    %s: met %.3f of its mass, %.3f of its speed left, momentum off by %.4f of the planet's, spin by %.4f, energy by %.3f %%\n", c.what,
                    double(h.met), left, push, spin, drift);
        CHECK(h.mass == p.mass);  // that stays, wherever the gas takes it
        CHECK_LT(std::abs(drift), 0.5);
        if (c.stays) {
            CHECK(h.met < 0.01f && left > 0.95 && e.published().bodies.size() == 2 && e.bookmarks().empty());
            continue;
        }
        CHECK(h.met > 1 && left < 0.4);
        CHECK_LT(push, 0.2);
        CHECK_LT(spin, 0.2);
        CHECK(e.published().bodies.size() == 1);
        CHECK(e.bookmarks().size() == 1 && e.bookmarks()[0].type == ImpactEvent::Type::Recollision);
        // It is back when time runs back, and falls in again.
        e.post([&](Engine& g) { g.scrubTo(0); g.branchHere(); });
        v.step();
        CHECK(e.liveState().hole[0].met == 0 && e.published().bodies.size() == 2);
        CHECK(v.runTo(c.end) && e.liveState().hole[0].met > 1 && e.published().bodies.size() == 1);
        v.done();
    }
}

TEST("scenes/a crash is seen coming in time while another one is going on") {
    // Two pairs of small worlds. One touches slowly, and a moment later the other one ten times as fast. Before each pair was told
    // for itself, that one was seen only once it had happened, and with steps as for the slow one its energy was off by 8 %.
    const auto pair = [](float y, float from, float fast) {
        return std::array{planet(0.3f, {-from, y, 0}, {fast, 0, 0}), planet(0.3f, {from, y, 0}, {-fast, 0, 0})};
    };
    const auto slow = pair(-20, 3, 2), quick = pair(20, 23.4f, 20);
    Unseen v({slow[0], slow[1], quick[0], quick[1]});
    if (!v.ok) return;
    const Engine& e = v.engine;
    v.begin();
    struct Step { double time, dt; };
    std::vector<Step> steps;
    gpu::Touch second{};  // as it was told last before it began
    bool both = false;
    v.engine.post([](Engine& g) { g.resume(); g.setSpeed(0.02f); });
    for (int i = 0; i < 20000 && double(e.liveState().timeHi) < 1.6; ++i) {
        v.step();
        const gpu::SimState s = e.liveState();
        steps.push_back({s.timeHi, s.dt});
        bool first = false, told = false;
        for (const gpu::Touch& t : s.touch) {
            const bool ahead = t.at > s.timeHi, isQuick = t.step < 0.004f;
            if (t.end <= 0) continue;
            if (ahead && isQuick) second = t, told = true;
            first |= !ahead && !isQuick && t.end > s.timeHi;
        }
        both |= first && told;
    }
    CHECK(both && second.step > 0);
    size_t in = 0;
    double longest = 0;
    for (const Step& s : steps)
        if (s.time > second.at && s.time < second.end) longest = std::max(longest, s.dt), ++in;
    std::printf("    from %.4f to %.4f steps of %.5f, seen %zu times: %.5f at most\n", second.at, second.end, second.step, in, longest);
    CHECK(in > 3);
    CHECK_LT(longest, 1.7 * second.step);  // a cycle keeps the steps that it began with, up to that
    CHECK(v.runTo(0.4));
    v.tell("after both");
    CHECK_LT(std::abs(v.telemetry().energyDriftPct), 0.5);
    v.done();
}

TEST("scenes/a run goes on from the middle of a crash with the steps it had there") {
    Unseen v({planet(1, {-4, 0.3f, 0}, {1, 0, 0}), planet(0.5f, {4, -0.3f, 0}, {-1, 0, 0})});
    if (!v.ok) return;
    Engine& e = v.engine;
    v.begin();
    CHECK(v.runTo(0.8));
    // The last moment at which they counted as meeting: too deep in each other for anyone to see that they are about to.
    const Snapshot* in = nullptr;
    for (size_t i = 0; i < e.recorder().size(); ++i)
        if (const Snapshot& s = e.recorder()[i]; s.state.touch[0].at < s.time && s.state.touch[0].end > s.time) in = &s;
    CHECK(in);
    if (!in) return;
    const gpu::Touch was = in->state.touch[0];
    const double time = in->time;
    CHECK(was.who == (1 | 2 << 8) && in->clumps.size() == 2);
    e.post([=](Engine& g) { g.scrubTo(units::hours(time)); g.branchHere(); g.setSpeed(0.02f); });
    for (int i = 0; i < 200 && (i < 3 || double(e.liveState().timeHi) <= time); ++i) v.step();
    const gpu::SimState s = e.liveState();
    std::printf("    from %.3f on, at %.3f steps of %.4f, at most %.4f until %.3f\n", time, double(s.timeHi), double(s.dt), double(s.touch[0].step), double(s.touch[0].end));
    CHECK(s.timeHi < was.end && s.touch[0].at == was.at && s.touch[0].end == was.end && s.touch[0].step == was.step && s.touch[0].who == was.who);
    CHECK(v.runTo(0.9) && e.liveState().touch[0].end == 0);
    v.done();
}

TEST("scenes/what cannot be is put right before it is calculated") {
    const auto put = [](std::vector<PlacedBody> bodies) {
        ImpactParams p;
        p.bodies = std::move(bodies);
        return sanitized(p).bodies;
    };
    const float nan = std::nanf("");
    CHECK(put({hole(1e5f)}).empty() && put({}).empty());  // there must be something that is made of matter
    CHECK(put({star(1), planet(1), hole(10)}).size() == 3);
    CHECK(put({planet(1), hole(1e5f)})[1].mass == kHeaviestNearPlanets && put({star(1), hole(1e5f)})[1].mass == 1e5f);
    CHECK(put({star(500), star(1e-4f)})[0].mass == kHeaviestStar && put({star(500), star(1e-4f)})[1].mass == kLightestStar);
    CHECK(put(std::vector<PlacedBody>(20, star(1))).size() == kMostBodies);
    std::vector<PlacedBody> many(7, hole(10));
    many.push_back(star(1));
    CHECK(put(many).size() == MAX_HOLES + 1);
    for (const PlacedBody& b : put({star(nan, {nan, 1e9f, 0}, {nan, -1e9f, 0}), planet(nan)}))
        CHECK(std::isfinite(b.mass) && std::isfinite(b.pos.x) && std::abs(b.pos.y) <= kSceneReach && std::isfinite(b.vel.x) && std::isfinite(b.vel.y));

    // Two on the same spot are moved apart, or their matter would be in one place.
    ScenarioBuilder builder;
    ImpactParams p;
    p.particleCount = 3000;
    p.bodies = {star(1), star(1), hole(100)};
    const Staging& s = builder.stage(p);
    CHECK(s.bodies.size() == 3 && s.solid().size() == 2);
    for (const BodyState& b : s.bodies) CHECK(std::isfinite(length(b.pos)) && std::isfinite(length(b.vel)));
}

TEST("scenes/bodies have names, and the heaviest comes first") {
    ScenarioBuilder builder;
    const auto names = [&](std::vector<PlacedBody> bodies) {
        ImpactParams p;
        p.particleCount = 3000;
        p.bodies = std::move(bodies);
        const Scene s = mixedFromStaging(builder.stage(p), 0);
        std::string all;
        for (const SceneBody& b : s.bodies) all += (all.empty() ? "" : ", ") + bodyName(b.kind, b.ordinal);
        std::printf("    %s\n", all.c_str());
        return all;
    };
    CHECK(names({star(1, {-3, 0, 0}), hole(1e5f, {60, 0, 0})}).find("STAR") != std::string::npos);
    const std::string two = names({star(1, {-3, 0, 0}), star(2, {3, 0, 0})});
    CHECK(two.find("STAR 1") != std::string::npos && two.find("STAR 2") != std::string::npos);
    const std::string earth = names({planet(1, {-3, 0, 0}), planet(0.1f, {3, 0, 0})});
    CHECK(earth.find("EARTH") != std::string::npos && earth.find("PLANET") != std::string::npos);
    CHECK(names({planet(1, {-3, 0, 0}), planet(1, {3, 0, 0})}).find("EARTH") == std::string::npos);  // which one?
}

TEST("scenes/a small star that sinks through a large one leaves the large one whole") {
    // The small one is denser, and squeezed inside the large one. Both are one, but its core still races through the middle.
    ImpactParams p;
    p.particleCount = 5500;
    p.bodies = {star(10, {-3, 0, 0}), star(1, {3, 0, 0})};
    ScenarioBuilder builder;
    const Staging& s = builder.stage(p);
    std::vector<ParticleInit> laid;
    builder.particles(laid);
    std::vector<uint32_t> material;
    for (const ParticleInit& q : laid) material.push_back(q.material);
    SceneWatch watch;
    watch.reset(s, material, float(s.mass / double(laid.size())));
    ParticleFrame f;
    f.resize(laid.size());
    const auto look = [&](const Vec3f& away, const Vec3f& vel, float squeezed) {  // from the large one, which stands still
        for (size_t i = 0; i < laid.size(); ++i) {
            const bool small = laid[i].material >> 1 & 7u;
            f.pos[i] = laid[i].pos - toFloat(s.bodies[small].pos) + (small ? away : Vec3f{});
            f.vel[i] = small ? vel : Vec3f{};
            f.rho[i] = laid[i].foundRho * (small ? squeezed : 1.0f);
            f.u[i] = laid[i].u;
        }
        Analysis a;
        watch.analyze(f, {}, a);
        std::printf("    %.2f from the middle, %.1f fast:", length(away), length(vel));
        for (const Clump& c : a.clumps) std::printf(" %.2f Suns", c.mass / kSun);
        std::printf(", %.1f %% in them\n", a.outcome.wholePercent);
        return a;
    };
    CHECK(look({4.5f, 0, 0}, {-1.0f, 0, 0}, 1).clumps.size() == 2);
    for (const float x : {0.4f, -0.7f}) {
        const Analysis both = look({x, 0, 0}, {-1.6f, 0, 0}, 4);
        CHECK(both.clumps.size() == 1 && both.clumps.front().mass > 10.9 * kSun);
    }
}

TEST("scenes/who circles a black hole does not come by it again and again, and no crash goes unseen") {
    // Moments as the recording has them, ten minutes apart. Two stars circle a giant hole, a third falls past it.
    ImpactParams p;
    p.particleCount = 3000;
    p.bodies = {hole(4.3e6f), star(6, {400, 0, 0}), star(3, {-440, 0, 0}), star(10, {0, 900, 0})};
    ScenarioBuilder builder;
    const Staging& s = builder.stage(p);
    const auto told = [&](const auto& at) {
        SceneWatch watch;
        watch.reset(s, {}, 1);
        std::vector<ImpactEvent> events;
        for (int k = 0; k < 60; ++k) {
            Analysis a;
            for (const BodyState& b : s.bodies)
                if (const std::optional<std::pair<Vec3d, Vec3d>> m = at(size_t(&b - s.bodies.data()), 0.2 * k))
                    a.clumps.push_back({b.id, b.type == BodyType::Hole ? ClumpKind::Hole : ClumpKind::Star, 1000, b.mass, b.radius, 0, 0, 0, m->first, m->second});
            // The heat of a crash after six moments, in a few of them.
            ImpactEvent e;
            if (watch.feed(0.2 * k, k < 6 ? 0 : k < 9 ? k - 5 : 4, {}, a, e)) events.push_back(e);
        }
        for (const ImpactEvent& e : events) std::printf("    %d at %.2f\n", int(e.type), e.time);
        return events;
    };
    const auto circle = [](double r, double turn, double t) {
        const double w = turn * 0.13, far = r * (1 + 2e-3 * std::sin(9 * t));  // no circle is perfect
        return std::pair{Vec3d{far * std::cos(w * t), far * std::sin(w * t), 0}, Vec3d{-r * w * std::sin(w * t) + 0.02 * r * std::cos(9 * t) * std::cos(w * t), r * w * std::cos(w * t), 0}};
    };
    using Seen = std::optional<std::pair<Vec3d, Vec3d>>;
    const std::vector<ImpactEvent> past = told([&](size_t body, double t) -> Seen {
        if (s.bodies[body].type == BodyType::Hole) return std::pair{Vec3d{}, Vec3d{}};
        if (body == 3) return std::pair{Vec3d{120, 900 - 200 * t, 0}, Vec3d{0, -200, 0}};
        return circle(400, body == 1 ? 1 : -1, t);
    });
    CHECK(past.size() == 1 && past[0].type == ImpactEvent::Type::Flyby && std::abs(past[0].time - 4.5) < 0.1);
    // Two that race into each other are fifty radii apart in one moment and gone in the next.
    const std::vector<ImpactEvent> crash = told([&](size_t body, double t) -> Seen {
        if (s.bodies[body].type == BodyType::Hole) return std::pair{Vec3d{}, Vec3d{}};
        if (body == 3) return std::pair{Vec3d{0, 900, 0}, Vec3d{}};
        const double x = 145 * (body == 1 ? 1.1 - t : t - 1.1);
        if (t > 1.1) return {};
        return std::pair{Vec3d{400 + x, 0, 0}, Vec3d{body == 1 ? -145.0 : 145.0, 0, 0}};
    });
    CHECK(crash.size() == 1 && crash[0].type == ImpactEvent::Type::PeakImpact);
    // A star between two giant holes that is torn before it got closest to either: seen from both of them, but told once.
    p.bodies = {hole(4.3e6f, {-190, 0, 0}), hole(4.3e6f, {190, 0, 0}), star(30, {0, 900, 0})};
    CHECK(builder.stage(p).bodies.size() == 3);
    const std::vector<ImpactEvent> torn = told([&](size_t body, double t) -> Seen {
        if (s.bodies[body].type == BodyType::Hole) return std::pair{Vec3d{body == 0 ? -190.0 : 190.0, 0, 0}, Vec3d{}};
        if (t > 3.5) return {};
        return std::pair{Vec3d{20, 900 - 200 * t, 0}, Vec3d{0, -200, 0}};
    });
    CHECK(torn.size() == 1 && torn[0].type == ImpactEvent::Type::Flyby);
    // A planet between two stars that nearly touch falls into one of them, not into both. The first one has it a little earlier, or
    // the second one, or both at once.
    p.bodies = {star(1), star(1, {2.2f, 0, 0}), planet(1, {1.1f, 4, 0})};
    CHECK(builder.stage(p).bodies.size() == 3);
    for (const double nearer : {0.0, -0.5, 0.5}) {
        const std::vector<ImpactEvent> fall = told([&](size_t body, double t) -> Seen {
            if (s.bodies[body].type == BodyType::Star) return std::pair{Vec3d{body == 0 ? 0 : 2.2, 0, 0}, Vec3d{}};
            if (t > 1.9) return {};
            return std::pair{Vec3d{1.1 + nearer, 4 - 2 * t, 0}, Vec3d{0, -2, 0}};
        });
        CHECK(fall.size() == 1 && fall[0].type == ImpactEvent::Type::Recollision);
    }
}

TEST("scenes/the picture widens with the cloud that a star throws off, not with the first particle") {
    ImpactParams p;
    p.particleCount = 4000;
    p.bodies = {star(1)};
    ScenarioBuilder builder;
    const Staging& s = builder.stage(p);
    std::vector<ParticleInit> laid;
    builder.particles(laid);
    std::vector<uint32_t> material;
    for (const ParticleInit& q : laid) material.push_back(q.material);
    const auto wide = [&](size_t away) {  // so many of them fly off, twice as far out as the star reaches
        ParticleFrame f;
        f.resize(laid.size());
        for (size_t i = 0; i < laid.size(); ++i) {
            const bool gone = i % (laid.size() / 400) == 0 && i / (laid.size() / 400) < away;
            const Vec3f out = normalize(laid[i].pos + Vec3f{1e-6f, 0, 0});
            f.pos[i] = gone ? out * 2.0f : laid[i].pos;
            f.vel[i] = gone ? out * 3.0f : Vec3f{};
            f.rho[i] = laid[i].foundRho;
            f.u[i] = laid[i].u;
        }
        SceneWatch watch;
        watch.reset(s, material, float(s.mass / double(laid.size())));
        Analysis a;
        watch.analyze(f, {}, a);
        std::printf("    %.2f %% on their way out: %.3f Sun radii wide\n", a.outcome.escapingPercent, a.outcome.extent);
        CHECK_NEAR(a.outcome.escapingPercent, 100.0 * double(away) / double(laid.size()), 0.01);
        return a.outcome.extent;
    };
    const double still = wide(0);
    CHECK_NEAR(wide(1), still, 0.02 * still);
    CHECK(wide(200) > 2.5 * still);
}

TEST("scenes/played back, a body goes its way evenly while another one is lost") {
    ImpactParams p;
    p.particleCount = 4000;
    p.bodies = {star(1), {BodyType::Star, 1.0f, 0.3f, {6.0f, 0, 0}, {}}};
    ScenarioBuilder builder;
    const Staging& s = builder.stage(p);
    Recorder r;
    const std::vector<uint32_t> words(8 * SNAPSHOT_WORDS);
    r.reset(8, {size_t(1) << 20}, 1.0);
    const auto moment = [&](double time, std::initializer_list<uint32_t> bodies) {
        r.append(time, {}, words.data());
        Snapshot& x = *r.find(r.back().serial);
        for (uint32_t id : bodies) {
            Clump c;
            c.id = id;
            c.kind = ClumpKind::Star;
            c.mass = 1e-6;  // too little to pull at the other one
            c.radius = 1;
            c.pos = {id == 1 ? time : 40.0, 0, 0};
            c.vel = {id == 1 ? 1.0 : 0.0, 0, 0};
            x.clumps.push_back(c);
        }
        x.outcome.middle = {2 * time, 0, 0};
        x.outcome.drift = {2, 0, 0};
        x.outcome.extent = 1;
        x.analyzed = true;
    };
    moment(1, {1, 2});
    moment(2, {1});
    for (int i = 0; i <= 10; ++i) {
        const double t = 1 + 0.1 * i;
        const Scene q = mixedFromRecording(s, r, t);
        CHECK_NEAR(q.find(1)->pos.x, t, 1e-5);
        CHECK_NEAR(q.middle.x, 2 * t, 1e-5);
        CHECK_NEAR(q.drift.x, 2, 1e-5);
        CHECK((q.find(2) != nullptr) == (i < 5));
    }
}

TEST("scenes/matter that gets away from a giant hole is told by its true pull") {
    // Four particles far apart around a hole of one, so light that they are none of its concern. Two of them just as fast
    // as matter that falls in from far away and comes out again, a little more and a little less.
    Staging s;
    ImpactParams p;
    p.bodies = {hole(1e7f), star(1)};
    ScenarioBuilder builder;
    s = builder.stage(p);
    const BodyState& h = s.bodies[0];
    SceneWatch watch;
    std::vector<uint32_t> material(4000, 0);
    watch.reset(s, material, float(s.mass / 4000));
    std::vector<gpu::Hole> holes(1);
    holes[0].mass = float(h.mass);
    holes[0].horizon = float(h.radius);
    ParticleFrame f;
    f.resize(4000);
    const double r = 3 * h.radius, away = std::sqrt(-2 * h.mass * double(holeDepth(float(h.radius / r))) / r), newton = std::sqrt(2 * h.mass / r);
    for (size_t i = 0; i < f.size(); ++i) {  // in all directions, or they would hold together
        const double a = 2.399963 * double(i), z = 1 - 2 * (double(i) + 0.5) / 4000, side = std::sqrt(1 - z * z);
        const Vec3d way{side * std::cos(a), side * std::sin(a), z};
        f.pos[i] = toFloat(way * r);
        f.vel[i] = toFloat(way * (away * (i % 4 ? 0.99 : 1.01)));
        f.rho[i] = 1e-3f;
        f.u[i] = 1.0f;
    }
    Analysis a;
    watch.analyze(f, holes, a);
    std::printf("    %.1f %% get away. They need %.1f, Newton asks for %.1f\n", a.outcome.escapingPercent, away, newton);
    CHECK_NEAR(a.outcome.escapingPercent, 25, 0.1);
    CHECK(away > 1.2 * newton);
}

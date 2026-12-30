// Galaxies: one by itself stays what it is, two pass each other when and where it was foretold, and every picture of them is made of
// sharp points, live, played back and out of a file.
#include <unistd.h>

#include <atomic>
#include <filesystem>

#include "check.h"
#include "core/galaxy.h"
#include "core/galaxy_watch.h"
#include "core/run_file.h"
#include "core/scenario.h"
#include "core/snapshot.h"
#include "core/units.h"
#include "engine/engine.h"
#include "engine/night.h"
#include "shared/galaxy.h"

using namespace theia;

namespace {

constexpr uint32_t kMany = kFewestInGalaxies, kWide = 480, kHigh = 400;
constexpr double kKms = 874.06;  // the unit of speed

PlacedBody galaxy(float billions, Vec3f pos = {}, Vec3f vel = {}, double lean = 0, double toward = 0) {
    PlacedBody b{BodyType::Galaxy, billions, 0.3f, pos, vel};
    b.told = liesAs(lean, toward);
    return b;
}
// Ours and its neighbor, close to each other already and fast, so that they pass within a hundred million years.
std::vector<PlacedBody> meeting() {
    return {galaxy(kMilkyWaySuns, {-2.6f, 0.3f, 0}, {1.0f, -0.12f, 0}, 0.45, 2.2), galaxy(kAndromedaSuns, {1.9f, -0.2f, 0}, {-0.72f, 0.09f, 0}, 0.95, -1.0)};
}
ImpactParams of(std::vector<PlacedBody> bodies) {
    ImpactParams p;
    p.particleCount = kMany;
    p.bodies = std::move(bodies);
    return p;
}

// The app's engine, drawing off screen, and the physics as fast as it goes.
class Flight {
public:
    Engine engine;
    double now = 1;
    bool ok = false;

    explicit Flight(const std::vector<PlacedBody>& bodies = {}) : engine(options()) {
        ok = engine.init({}, false);
        if (!ok) std::printf("    %s\n", engine.error().c_str());
        CHECK(ok);
        if (!ok) return;
        engine.attachOffscreen(kWide, kHigh, 1.0f);
        engine.post([=](Engine& e) {
            e.setOverlays(0);
            e.setSpeed(1000);
            if (!bodies.empty()) e.setParams(of(bodies));
        });
        frames(2);
    }
    static Engine::Options options() {
        Engine::Options o;
        o.validation = true;
        o.autoParticles = kMany;
        o.solverMs = 1e6;
        return o;
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i) engine.frame(now += 0.05);
    }
    double hours() const { return units::hours(engine.recorder().endTime()); }
    void start() {
        engine.post([](Engine& e) { e.start(); });
        for (int i = 0; i < 2000 && engine.recorder().size() == 0; ++i) frames(1);
        CHECK(engine.recorder().size() > 0);
    }
    void runTo(double end) {
        engine.post([](Engine& e) { e.goLive(); e.resume(); });
        for (int i = 0; i < 20000 && hours() < end; ++i) frames(1);
        CHECK(hours() >= end);
        // So fast, the clock is ahead of the picture, because it cannot know yet how long the newest steps were. Within a few seconds
        // both agree again.
        engine.post([](Engine& e) { e.setSpeed(0.1f); });
        frames(100);
        engine.waitForAnalysis();
        engine.post([](Engine& e) { e.pause(); e.setSpeed(1000); });
        frames(8);  // published ten times a second
    }
    Telemetry telemetry() const { return engine.published().telemetry; }
    // The camera goes to where it wants to be and stays there, whatever moves.
    void arrive() {
        engine.post([](Engine& e) { e.snap(CameraSnap::Auto); });
        frames(400);
        engine.post([](Engine& e) { e.snap(CameraSnap::Manual); });
    }
    std::vector<uint8_t> rested() {
        frames(3);
        for (int i = 0; i < 200 && engine.frame(now += 0.05); ++i) {}
        return engine.readPixels();
    }
    std::vector<uint8_t> at(double time) {
        engine.post([=](Engine& e) { e.scrubTo(time); });
        return rested();
    }
    ParticleFrame moment(size_t i) const {
        ParticleFrame f;
        decodeSnapshot({engine.recorder()[i].words.get(), size_t(kMany) * SNAPSHOT_WORDS}, f, 256);
        return f;
    }
    void done() { CHECK(engine.device().validationErrors() == 0); }
};

SavedRun throughFile(Flight& r) {
    SavedRun run;
    r.engine.post([&](Engine& e) { run = e.capture(); });
    r.frames(1);
    CHECK(!run.moments.empty());
    const std::string path = (std::filesystem::temp_directory_path() / ("theia-galaxies-test-" + std::to_string(getpid()) + ".run")).string();
    std::atomic<float> progress;
    CHECK(writeRun(path, std::move(run), progress) == RunFile::Ok);
    CHECK(readRun(path, run) == RunFile::Ok);
    std::filesystem::remove(path);
    return run;
}

// Of 255 on average, and of the square of 16 dots that is off by most.
struct Gap { double mean = 0, square = 0; };
Gap between(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    constexpr uint32_t kSide = 16;
    Gap gap;
    for (uint32_t y = 0; y < kHigh; y += kSide)
        for (uint32_t x = 0; x < kWide; x += kSide) {
            double sum = 0;
            for (uint32_t k = 0; k < kSide * kSide; ++k)
                for (uint32_t c = 0; c < 3; ++c) {
                    const size_t dot = 4 * (size_t(y + k / kSide) * kWide + x + k % kSide) + c;
                    const int d = int(a[dot]) - int(b[dot]);
                    sum += d;
                    gap.mean += std::abs(d) / (3.0 * kWide * kHigh);
                }
            gap.square = std::max(gap.square, std::abs(sum) / (3 * kSide * kSide));
        }
    return gap;
}
// The share of dots with no light at all, and how much more light there is in one with a star than in those two dots beside it.
struct Points { double dark = 0, stands = 0; };
Points points(const std::vector<uint8_t>& px) {
    const auto light = [&](uint32_t x, uint32_t y) { const uint8_t* p = &px[4 * (size_t(y) * kWide + x)]; return double(p[0]) + p[1] + p[2]; };
    Points out;
    double stars = 0;
    for (uint32_t y = 2; y + 2 < kHigh; ++y)
        for (uint32_t x = 2; x + 2 < kWide; ++x) {
            const double here = light(x, y);
            out.dark += (here == 0) / (double(kWide - 4) * (kHigh - 4));
            if (here < 200 || here < light(x - 1, y) || here < light(x + 1, y) || here < light(x, y - 1) || here < light(x, y + 1)) continue;
            ++stars;
            out.stands += here / (1 + 0.25 * (light(x - 2, y) + light(x + 2, y) + light(x, y - 2) + light(x, y + 2)));
        }
    out.stands /= std::max(stars, 1.0);
    return out;
}

// How far from its axis half of a disc's stars are and nine tenths, how thick it is, and how far from the middle half of the old stars
// in the ball there are.
struct Shape { double half = 0, most = 0, thick = 0, ball = 0; };
Shape shapeOf(const ParticleFrame& f, const std::vector<ParticleInit>& made) {
    std::vector<double> out, old;
    double high = 0;
    Vec3d middle;
    for (size_t i = 0; i < f.size(); ++i)
        if ((made[i].material & 3u) == GALAXY_BULGE) middle += toDouble(f.pos[i]), old.push_back(0);
    middle = middle / double(old.size());
    old.clear();
    for (size_t i = 0; i < f.size(); ++i) {
        const Vec3d at = toDouble(f.pos[i]) - middle;
        if ((made[i].material & 3u) == GALAXY_BULGE) old.push_back(length(at));
        if ((made[i].material & 3u) != GALAXY_DISC) continue;
        out.push_back(std::hypot(at.x, at.y));
        high += std::abs(at.z);
    }
    std::sort(out.begin(), out.end());
    std::sort(old.begin(), old.end());
    return {out[out.size() / 2], out[out.size() * 9 / 10], high / double(out.size()), old[old.size() / 2]};
}

}  // namespace

TEST("galaxies/each has as many stars, gas and dark matter as the real one, and turns as fast") {
    for (const bool ours : {true, false}) {
        const GalaxyModel model = ours ? milkyWay() : andromeda();
        const double billions = model.mass() * units::kGalaxies.mass() / units::kSunEarths / 1e9;
        const GalaxyParticles made = makeGalaxies(std::span{&model, 1}, kMany, 7);
        CHECK(made.all.size() == kMany && made.split.gas % 64 == 0 && made.split.starsEnd % 64 == 0);
        double mass[4]{}, all = 0, shines = 0, round = 0, at = 0;
        Vec3d drift, middle;
        for (size_t i = 0; i < made.all.size(); ++i) {
            const ParticleInit& q = made.all[i];
            const uint32_t part = q.material & 3u;
            const double m = made.split.mass[i < made.split.gas ? 0 : i < made.split.starsEnd ? 1 : 2];
            CHECK((part == GALAXY_GAS) == (i < made.split.gas) && (part == GALAXY_DARK) == (i >= made.split.starsEnd));
            mass[part] += m;
            all += m;
            drift += toDouble(q.vel) * m;
            if (part != GALAXY_DARK) shines += m, middle += toDouble(q.pos) * m;
            // Where the Sun is: 26,000 light-years from the middle.
            if (const double r = std::hypot(q.pos.x, q.pos.y); part == GALAXY_DISC && std::abs(r - 0.8) < 0.1)
                round += (double(q.pos.x) * q.vel.y - double(q.pos.y) * q.vel.x) / r, ++at;
        }
        std::printf("    %s: %.0f billion Suns, of these gas %.1f, disc %.1f, middle %.1f; at the Sun's place it turns at %.0f km/s\n", ours ? "Milky Way" : "Andromeda",
                    billions, billions * mass[GALAXY_GAS] / all, billions * mass[GALAXY_DISC] / all, billions * mass[GALAXY_BULGE] / all, kKms * round / at);
        CHECK_NEAR(billions, ours ? kMilkyWaySuns : kAndromedaSuns, 5);
        CHECK_NEAR(all, model.mass(), 1e-3 * model.mass());
        CHECK_NEAR(mass[GALAXY_DISC] / all, model.disc.mass / model.mass(), 0.02 * model.disc.mass / model.mass());
        CHECK(kKms * std::abs(round / at) > (ours ? 200 : 220) && kKms * std::abs(round / at) < (ours ? 245 : 275));
        CHECK_LT(length(drift) / all, 0.004);
        CHECK_LT(length(middle) / shines, 0.02);
    }
}

TEST("galaxies/how a disc lies and the light of newborn stars come back from the few bits they are kept in") {
    for (double lean = 0; lean < 3.1; lean += 0.31)
        for (double toward = -3.1; toward < 3.1; toward += 0.41) {
            const uint32_t lies = liesAs(lean, toward);
            CHECK(uint32_t(float(lies)) == lies);  // it goes through a float to the app and back
            CHECK_NEAR(leanOf(lies), lean, 1e-3);
            CHECK_NEAR(std::remainder(towardOf(lies) - toward, 2 * kPi), 0, 2e-3);
        }
    for (float s = 2e-6f; s < 0.9f; s *= 1.7f) {
        CHECK_NEAR(shineOf(packShine(s, 0.01f)) / s, 1, 0.03);
        CHECK_NEAR(shineOf(packShine(0.01f, s) >> 8) / s, 1, 0.03);
    }
}

TEST("galaxies/what cannot be is put right before it is calculated") {
    ImpactParams p = of({galaxy(1.0f, {500, 0, 0}), {BodyType::Star, 1.0f}, galaxy(1e6f), {BodyType::Hole, 1.0f}, galaxy(300), galaxy(400), galaxy(500)});
    const ImpactParams q = sanitized(p);
    CHECK(q.bodies.size() == kMostGalaxies);
    for (const PlacedBody& b : q.bodies) CHECK(b.type == BodyType::Galaxy && b.mass >= kLightestGalaxy && b.mass <= kHeaviestGalaxy && std::abs(b.pos.x) <= kGalaxyReach);
    CHECK(fewestFor(q) == kFewestInGalaxies);
}

// Two that come, pass each other, come back and sink into each other, each moved as a whole.
TEST("galaxies/a pass is told once, and what stays in one place for long enough is one galaxy from then on") {
    ScenarioBuilder builder;
    const Staging s = builder.stage(of(meeting()));
    std::vector<ParticleInit> made;
    builder.particles(made);
    std::vector<uint32_t> material;
    for (const ParticleInit& q : made) material.push_back(q.material);
    const auto apart = [](double t) { return t < 6 ? t - 2 : 4.0 * std::exp(1.2 * (6 - t)); };  // closest at 2, in one place from 8.7 on
    const auto at = [&](double t) {
        ParticleFrame f;
        f.resize(made.size());
        for (size_t i = 0; i < made.size(); ++i) {
            const bool second = material[i] >> GALAXY_WHICH == 1;
            const Vec3d from = s.bodies[second].pos;
            f.pos[i] = toFloat(toDouble(made[i].pos) - from + (second ? Vec3d{apart(t), 0.4 * std::exp(-t), 0} : Vec3d{}));
            f.vel[i] = second ? Vec3f{float((apart(t + 0.01) - apart(t - 0.01)) / 0.02), 0, 0} : Vec3f{};
        }
        return f;
    };
    GalaxyWatch watch, again;
    watch.reset(s, material);
    std::vector<ImpactEvent> told, toldAgain;
    Analysis a, then;
    for (double t = 0; t < 12; t += 0.25) {
        watch.analyze(t, at(t), a);
        for (ImpactEvent e; watch.feed(t, a, e);) told.push_back(e);
        if (t == 7) then = a, CHECK(a.clumps.size() == 2);
    }
    for (const ImpactEvent& e : told) std::printf("    %s at %.2f\n", e.type == ImpactEvent::Type::Flyby ? "pass" : "one galaxy", e.time);
    CHECK(told.size() == 2);
    if (told.size() == 2) {
        CHECK(told[0].type == ImpactEvent::Type::Flyby && told[1].type == ImpactEvent::Type::Recollision);
        CHECK_NEAR(told[0].time, 2.0, 0.1);
        CHECK_NEAR(told[1].time, 8.75, 0.26);
    }
    CHECK(a.clumps.size() == 1 && a.clumps[0].id == 1);
    CHECK(std::all_of(a.membership.begin(), a.membership.end(), [](uint8_t m) { return m == 1; }));

    // From a branch in between, the pass is not told a second time.
    again.reset(s, material);
    again.restore(7, then.membership, then);
    for (double t = 7.25; t < 12; t += 0.25) {
        again.analyze(t, at(t), a);
        for (ImpactEvent e; again.feed(t, a, e);) toldAgain.push_back(e);
    }
    CHECK(toldAgain.size() == 1 && toldAgain[0].type == ImpactEvent::Type::Recollision);
}

TEST("galaxies/one by itself keeps its disc and its books") {
    Flight r({galaxy(kMilkyWaySuns)});
    if (!r.ok) return;
    r.start();
    r.runTo(1.2);  // 60 million years
    ScenarioBuilder builder;
    builder.stage(of({galaxy(kMilkyWaySuns)}));
    std::vector<ParticleInit> made;
    builder.particles(made);
    const Shape first = shapeOf(r.moment(0), made), last = shapeOf(r.moment(r.engine.recorder().size() - 1), made);
    const Telemetry t = r.telemetry();
    std::printf("    half within %.3f and %.3f, most within %.3f and %.3f, thick %.4f and %.4f, the ball %.3f and %.3f\n", first.half, last.half, first.most, last.most,
                first.thick, last.thick, first.ball, last.ball);
    std::printf("    energy off %.3f %%, spin %.3f %%, in it %.1f %%\n", t.energyDriftPct, t.angularMomentumDriftPct, t.outcome.wholePercent);
    // The fewer particles, the more they shake each other: with 100,000 it stays within 2 % where it is 8 % here.
    CHECK_NEAR(last.half / first.half, 1, 0.12);
    CHECK_NEAR(last.most / first.most, 1, 0.05);
    CHECK_NEAR(last.thick / first.thick, 1, 0.45);
    CHECK_NEAR(last.ball / first.ball, 1, 0.16);
    CHECK_LT(std::abs(t.energyDriftPct), 0.1);
    CHECK_LT(std::abs(t.angularMomentumDriftPct), 0.1);
    CHECK(t.outcome.wholePercent > 98);
    r.done();
}

// Earth goes with one of the stars. What is up and what is ahead there follows from where the other galaxy is.
TEST("galaxies/Earth lies in the disc of the first one, and the other one stands high in its night") {
    ScenarioBuilder builder;
    const Staging s = builder.stage(of(meeting()));
    std::vector<ParticleInit> made;
    builder.particles(made);
    CHECK(made[s.sun.particle].material == GALAXY_DISC);
    const Vec3d out = s.sun.pos - s.bodies[0].pos;
    std::printf("    Earth is %.3f from the middle\n", length(out));
    CHECK_NEAR(length(out), 0.8, 0.05);
    CHECK_NEAR(skylight(s, sceneFromStaging(s), s.sun.pos), 1, 0.35);
    for (const Vec3d& way : {Vec3d{3, 1, 0.2}, Vec3d{-2, 0.1, 0}, Vec3d{0, 0, 5}, Vec3d{0.01, 0, -1}}) {
        const Stand is = standUnder(way);
        CHECK_NEAR(length(is.up), 1, 1e-9);
        CHECK_NEAR(length(is.ahead), 1, 1e-9);
        CHECK_NEAR(dot(is.up, is.ahead), 0, 1e-9);
        CHECK_NEAR(std::asin(dot(normalize(way), is.up)), kOtherAbove, 1e-9);
        CHECK_NEAR(dot(normalize(way), cross(is.up, is.ahead)), 0, 1e-9);
    }
}

TEST("galaxies/the night sky is the same live and played back, and the way out of it ends where it began") {
    Flight r(meeting());
    if (!r.ok) return;
    const auto night = [&] {
        r.engine.post([](Engine& e) { e.snap(CameraSnap::Ground); });
        r.frames(100);
    };
    const auto stands = [&] {  // on Earth, under the other galaxy
        const Staging& s = r.engine.staging();
        const CameraMatrices eye = r.engine.camera().matrices();
        const SceneBody* other = r.engine.scene().find(s.bodies[1].id);
        CHECK(other);
        CHECK_LT(length(toDouble(eye.eye) - sunAt(s, r.engine.recorder(), units::fromHours(r.engine.frameClock().hours)).pos), 2e-3);
        float x = 0, y = 0, depth = 0;
        CHECK(other && eye.project(other->pos, x, y, depth));
        std::printf("    it is seen at %.0f, %.0f of %u x %u\n", double(x), double(y), kWide, kHigh);
        CHECK_NEAR(x / float(kWide), 0.5, 0.02);
        CHECK_NEAR(y / float(kHigh), 0.28, 0.08);
    };
    night();
    CHECK(r.engine.published().camera == CameraSnap::Ground);
    stands();
    // Below are land and water, neither black nor full of points.
    const std::vector<uint8_t> sky = r.rested();
    const auto light = [&](uint32_t from, uint32_t to) {
        double sum = 0;
        for (size_t i = size_t(from) * kWide * 4; i < size_t(to) * kWide * 4; ++i) sum += i % 4 < 3 ? sky[i] : 0;
        return sum / (3.0 * kWide * (to - from));
    };
    std::printf("    of 255, %.1f in the sky, %.1f in the mountains, %.1f in the water\n", light(0, 200), light(256, 276), light(300, 340));
    CHECK(light(256, 276) > 8 && light(300, 340) > 2 && light(300, 340) < 60);

    r.start();
    r.runTo(0.3);
    r.frames(60);
    stands();
    const std::vector<uint8_t> live = r.rested();
    const double here = r.engine.frameClock().hours;
    r.runTo(0.5);
    r.engine.post([=](Engine& e) { e.scrubTo(here); });
    r.frames(60);
    stands();
    const std::vector<uint8_t> played = r.rested();
    const Gap gap = between(live, played);
    std::printf("    live and played back %.2f of 255 apart, at most %.1f in one place\n", gap.mean, gap.square);
    CHECK_LT(gap.mean, 2.5);
    CHECK_LT(gap.square, 5);

    r.arrive();
    const std::vector<uint8_t> outside = r.rested();
    CHECK(r.engine.camera().flight() == 0 && between(outside, played).mean > 3);
    night();
    CHECK(between(played, r.rested()).mean < 0.5);
    r.arrive();
    const Gap back = between(outside, r.rested());
    std::printf("    out there again %.2f of 255 apart, at most %.1f in one place\n", back.mean, back.square);
    CHECK_LT(back.mean, 0.5);
    r.done();
}

// A picture is made for the scene it shows, also the very first one of it, when all before were of a scene that is drawn in another way.
TEST("galaxies/the first picture of another scene is one of that scene, on the way in and on the way out") {
    Flight r(meeting());
    if (!r.ok) return;
    ImpactParams planets;
    planets.particleCount = 8192;
    r.engine.post([](Engine& e) { e.snap(CameraSnap::Manual); });  // it is where it should be at once
    r.frames(10);
    const auto change = [&](const char* to, const ImpactParams& p) {
        r.engine.post([=](Engine& e) { e.setParams(p, true); });
        r.frames(1);
        const std::vector<uint8_t> first = r.engine.readPixels();
        r.frames(2);
        const std::vector<uint8_t> later = r.engine.readPixels();
        const Gap gap = between(first, later);
        double light = 0;
        for (size_t i = 0; i < later.size(); ++i) light += i % 4 < 3 ? later[i] / (3.0 * kWide * kHigh) : 0;
        std::printf("    to %s: the first picture %.2f of 255 off, at most %.1f in one place, all light is %.2f\n", to, gap.mean, gap.square, light);
        CHECK(light > 1);
        CHECK_LT(gap.mean, 0.15 * light);
    };
    change("planets", planets);
    change("galaxies", of(meeting()));
    change("stars", of({{BodyType::Star, 1.0f, 0.3f, {-1, 0, 0}, {0.6f, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {1, 0, 0}, {-0.6f, 0, 0}}}));
    change("galaxies", of(meeting()));
    r.done();
}

// The ground of a planet and Earth at night are two places to stand on that know nothing of each other.
TEST("galaxies/from the ground of a planet into the night and back, no picture is taken from inside a planet") {
    Flight r;
    if (!r.ok) return;
    ImpactParams planets;
    planets.particleCount = 8192;
    const auto change = [&](const ImpactParams& p) {
        r.engine.post([=](Engine& e) { e.setParams(p, true); });
        r.frames(1);
        CHECK(r.engine.camera().flight() == 0);
        r.frames(20);
    };
    const auto down = [&](bool planet) {  // and there everything comes to rest, or the display would never sleep
        r.engine.post([](Engine& e) { e.snap(CameraSnap::Ground); });
        const double land = r.engine.staging().target.radius;
        int pictures = 0;
        while (++pictures < 300 && r.engine.frame(r.now += 0.05)) {
            if (!planet) continue;
            CHECK(length(r.engine.camera().matrices().eye - r.engine.scene().earth().pos) > 0.97 * land);
            CHECK(r.engine.camera().ground().buried() < 0.02);
        }
        CHECK(pictures < 300 && r.engine.camera().flight() == 1);
        return length(toDouble(r.engine.camera().matrices().eye - r.engine.scene().earth().pos));
    };
    change(planets);
    const double before = down(true);
    change(of(meeting()));
    down(false);
    change(planets);
    const double after = down(true);
    std::printf("    the eye is %.4f from the middle of the planet, and %.4f after the night\n", before, after);
    CHECK_NEAR(after, before, 2e-3);
    r.done();
}

TEST("galaxies/two pass each other as foretold, look the same live, played back and out of a file, and go on from a branch") {
    Flight r(meeting());
    if (!r.ok) return;
    const Meeting foretold = r.engine.published().telemetry.mode == RunMode::Staged ? ScenarioBuilder().stage(of(meeting())).forecast.first : Meeting{};
    CHECK(points(r.rested()).dark > 0.3);
    r.start();
    r.runTo(0.4);
    r.arrive();
    const double here = r.engine.frameClock().hours;
    const std::vector<uint8_t> live = r.rested();
    r.runTo(units::hours(foretold.time) + 0.35);
    const std::vector<ImpactEvent> told = r.engine.bookmarks();
    std::printf("    closest foretold after %.2f h\n", units::hours(foretold.time));
    CHECK(told.size() == 1 && told[0].type == ImpactEvent::Type::Flyby);
    if (told.size() == 1) CHECK_NEAR(told[0].time / foretold.time, 1, 0.06);
    const Telemetry t = r.telemetry();
    std::printf("    at %.2f h: in them %.1f %%, leaving %.1f %%, energy off %.3f %%, spin %.3f %%\n", t.hours, t.outcome.wholePercent, t.outcome.escapingPercent, t.energyDriftPct,
                t.angularMomentumDriftPct);
    CHECK_LT(std::abs(t.energyDriftPct), 0.5);
    CHECK_LT(std::abs(t.angularMomentumDriftPct), 0.3);

    // Here and there a point is in the dot beside it, but no place is brighter or darker.
    const std::vector<uint8_t> played = r.at(here);
    const Gap gap = between(live, played);
    std::printf("    live and played back %.2f of 255 apart, at most %.1f in one place\n", gap.mean, gap.square);
    CHECK_LT(gap.mean, 1.5);
    CHECK_LT(gap.square, 4);

    // Points, and nothing between them. What fuzziness spreads is there only when it is wanted.
    r.engine.post([](Engine& e) { e.setSoftness(1); });
    const Points sharp = points(live), soft = points(r.rested());
    r.engine.post([](Engine& e) { e.setSoftness(0); });
    CHECK(between(played, r.rested()).mean < 0.02);
    std::printf("    %.0f %% of the dots are black, with fuzziness %.0f %%; a star stands out %.0f times, with fuzziness %.1f times\n", 100 * sharp.dark, 100 * soft.dark,
                sharp.stands, soft.stands);
    CHECK(sharp.dark > 0.3 && sharp.stands > 3 * soft.stands);

    // Every way to color it shows something else, and the first one comes back as it was.
    for (const uint32_t view : {VIEW_VELOCITY, VIEW_MATERIAL}) {
        r.engine.post([=](Engine& e) { e.setViewMode(view); });
        CHECK(between(played, r.rested()).mean > 1);
    }
    r.engine.post([](Engine& e) { e.setViewMode(VIEW_THERMAL); });
    CHECK(between(played, r.rested()).mean < 0.02);

    // At a moment that was recorded the camera stands in exactly the same place again. In between, the file knows a little less about how
    // the middle of it all moves, and the camera is off by a hundredth of a dot or two, enough to put some stars into the next one.
    size_t kept = 0;
    while (kept + 1 < r.engine.recorder().size() && r.engine.recorder()[kept].time < units::fromHours(0.5)) ++kept;
    const double then = units::hours(r.engine.recorder()[kept].time);
    r.at(then);
    r.arrive();
    const std::vector<uint8_t> before = r.rested();
    const SavedRun run = throughFile(r);
    const ParticleFrame end = r.moment(r.engine.recorder().size() - 1);
    const double last = r.engine.recorder().endTime();
    Flight other;
    if (!other.ok) return;
    other.engine.post([=](Engine& e) { e.open(run); });
    other.at(then);
    other.arrive();
    const Gap opened = between(before, other.rested());
    std::printf("    out of the file %.4f of 255 apart, at most %.3f in one place\n", opened.mean, opened.square);
    CHECK_LT(opened.mean, 0.1);
    CHECK_LT(opened.square, 1);

    // From a branch it goes on as it did.
    other.engine.post([](Engine& e) { e.branchHere(); });
    other.frames(3);
    other.runTo(units::hours(last));
    const Recorder& moments = other.engine.recorder();
    size_t near = 0;
    for (size_t i = 0; i < moments.size(); ++i)
        if (std::abs(moments[i].time - last) < std::abs(moments[near].time - last)) near = i;
    const ParticleFrame there = other.moment(near);
    double off = 0;
    for (size_t i = 0; i < end.size(); ++i) {
        const Vec3d d = toDouble(there.pos[i]) - toDouble(end.pos[i]) - toDouble(end.vel[i]) * (moments[near].time - last);
        off += dot(d, d);
    }
    off = std::sqrt(off / double(end.size()));
    std::printf("    a branch comes to the same %.2f h later within %.4f\n", units::hours(last) - 0.5, off);
    CHECK_LT(off, 0.05);  // of a disc of 0.27
    CHECK(other.engine.bookmarks().size() == 1);
    other.done();
    r.done();
}

// The engine as the app drives it: launch, recording, replay, branching, slingshot and windows.
#include "core/units.h"
#include "engine/engine.h"

#include "check.h"

using namespace theia;

namespace {

constexpr uint32_t kParticles = 4096;

// An engine drawing off screen on its own clock.
class Rig {
public:
    Engine engine;
    double now = 1, frameTime;

    explicit Rig(double solverMs = 1e6, double frameTime_ = 0.05) : engine(options(solverMs)), frameTime(frameTime_) {
        ok = engine.init({}, false);
        if (!ok) std::printf("    %s\n", engine.error().c_str());
        CHECK(ok);
        if (ok) engine.attachOffscreen(320, 240, 1.0f);
    }
    bool ok = false;

    static Engine::Options options(double solverMs) {
        Engine::Options o;
        o.validation = true;
        o.autoParticles = kParticles;
        o.settleCycles = 5;
        o.solverMs = solverMs;
        o.renderScale = 0.28f;
        return o;
    }
    bool step() { return engine.frame(now += frameTime); }
    void frames(int n) {
        for (int i = 0; i < n; ++i) step();
    }
    template <class Done> bool until(Done done, int limit = 20000) {
        for (int i = 0; i < limit; ++i) {
            if (done()) return true;
            step();
        }
        return false;
    }
    void launch() {
        engine.post([](Engine& e) { e.start(); });
        CHECK(until([&] { return engine.mode() == RunMode::Running; }));
    }
    bool runTo(double hours) {
        return until([&] { return units::hours(engine.recorder().endTime()) >= hours; });
    }
    Telemetry telemetry() {
        frames(5);  // published ten times a second
        return engine.published().telemetry;
    }
    void done() { CHECK(engine.device().validationErrors() == 0); }
};

ImpactParams angled(float degrees) {
    ImpactParams p;
    p.particleCount = 0;  // the engine's own choice, like every other run here
    p.angleDeg = degrees;
    return p;
}

// Both recordings hold the same moments with the same bits, as far as both go.
void checkSameRecording(const Recorder& a, const Recorder& b, size_t atLeast) {
    const size_t n = std::min(a.size(), b.size());
    CHECK(n >= atLeast);
    size_t different = 0;
    for (size_t i = 0; i < n; ++i)
        different += a[i].time != b[i].time || std::memcmp(a[i].words.get(), b[i].words.get(), a.bytesPerSnapshot()) != 0;
    std::printf("    %zu snapshots compared, %zu differ\n", n, different);
    CHECK(different == 0);
}

}  // namespace

TEST("engine/a run repeats bit for bit, however it was set up and however fast frames come") {
    Rig a;
    a.launch();
    CHECK(a.runTo(0.85));
    a.engine.waitForAnalysis();

    Rig b(25.0, 0.017);  // physics in portions, a faster display
    b.frames(3);
    b.engine.post([](Engine& e) { e.setParams(angled(12)); });
    b.frames(30);
    b.engine.post([](Engine& e) { e.setParams(angled(70)); });
    b.frames(4);
    b.engine.post([](Engine& e) { e.setParams(angled(45)); });
    b.launch();
    CHECK(b.runTo(0.85));
    b.engine.waitForAnalysis();

    checkSameRecording(a.engine.recorder(), b.engine.recorder(), 38);
    CHECK(a.engine.bookmarks().size() == 1 && b.engine.bookmarks().size() == 1);
    if (!a.engine.bookmarks().empty() && !b.engine.bookmarks().empty())
        CHECK(a.engine.bookmarks()[0].time == b.engine.bookmarks()[0].time);
    a.done();
    b.done();
}

TEST("engine/replay, scrubbing and branching") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.0));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    CHECK(e.mode() == RunMode::Paused);
    const double end = r.telemetry().endHours, live = e.frameClock().hours;
    CHECK(e.bookmarks().size() == 1);
    if (e.bookmarks().empty()) return;
    const ImpactEvent impact = e.bookmarks()[0];
    const double impactHours = units::hours(impact.time);
    std::printf("    impact at %.3f h, recorded to %.3f h\n", impactHours, end);
    CHECK(impact.type == ImpactEvent::Type::PeakImpact);
    CHECK_NEAR(impactHours, 0.72, 0.08);

    // Paused, the shown moment stands still.
    r.frames(20);
    CHECK_NEAR(e.frameClock().hours, live, 1e-9);

    e.post([](Engine& g) { g.scrubTo(0.4); });
    CHECK_NEAR(r.telemetry().hours, 0.4, 1e-6);
    CHECK(e.mode() == RunMode::Replay);
    r.frames(20);
    CHECK_NEAR(e.frameClock().hours, 0.4, 1e-6);

    // Forward at double speed: 0.4 simulated hours a second, and the impact is felt in passing.
    const uint32_t pulses = e.frameClock().pulses;
    e.post([](Engine& g) { g.replay(2.0f); });
    r.frames(1);
    double from = e.frameClock().hours;
    r.frames(10);
    CHECK_NEAR(e.frameClock().hours - from, 10 * r.frameTime * 0.4, 1e-6);
    CHECK(e.frameClock().pulses == pulses);
    CHECK(r.until([&] { return e.frameClock().hours > impactHours + 0.02; }, 200));
    CHECK(e.frameClock().pulses == pulses + 1);

    e.post([](Engine& g) { g.replay(-0.5f); });
    r.frames(1);
    from = e.frameClock().hours;
    r.frames(10);
    CHECK_NEAR(e.frameClock().hours - from, -10 * r.frameTime * 0.1, 1e-6);
    e.post([](Engine& g) { g.stopReplay(); });
    r.frames(2);
    from = e.frameClock().hours;
    r.frames(10);
    CHECK_NEAR(e.frameClock().hours, from, 1e-9);

    e.post([](Engine& g) { g.scrubTo(1e6); });
    CHECK_NEAR(r.telemetry().hours, end, 1e-6);
    e.post([](Engine& g) { g.scrubTo(-3); });
    CHECK_NEAR(r.telemetry().hours, 0, 1e-6);
    e.post([](Engine& g) { g.goLive(); });
    r.frames(2);
    CHECK(e.mode() == RunMode::Paused);
    CHECK_NEAR(e.frameClock().hours, live, 1e-6);

    // Branch before the impact: the future is dropped, the past stays, and the impact comes again.
    const size_t before = e.recorder().size();
    const double drift = e.published().telemetry.energyDriftPct;
    e.post([](Engine& g) { g.scrubTo(0.5); });
    r.frames(2);
    e.post([](Engine& g) { g.branchHere(); });
    r.step();
    CHECK(e.mode() == RunMode::Running);
    CHECK(e.recorder().size() < before);
    CHECK(e.bookmarks().empty());
    CHECK_NEAR(units::hours(e.recorder().endTime()), 0.5, 0.03);
    CHECK_NEAR(r.telemetry().branchedAtHours, 0.5, 0.03);
    CHECK(r.runTo(1.0));
    e.waitForAnalysis();
    CHECK(e.bookmarks().size() == 1);
    if (!e.bookmarks().empty()) CHECK_NEAR(units::hours(e.bookmarks()[0].time), impactHours, 0.05);
    const Telemetry t = r.telemetry();
    std::printf("    energy drift %.4f %% before the branch, %.4f %% after it\n", drift, t.energyDriftPct);
    CHECK_LT(std::abs(t.energyDriftPct), 0.3);
    for (size_t i = 1; i < e.recorder().size(); ++i) CHECK(e.recorder()[i].time > e.recorder()[i - 1].time);

    e.post([](Engine& g) { g.reset(); });
    r.frames(3);
    CHECK(e.mode() == RunMode::Staged);
    CHECK(r.telemetry().hours == 0);
    r.done();
}

TEST("engine/the slingshot aims and launches") {
    Rig r;
    Engine& e = r.engine;
    r.frames(5);
    const Vec3d start = e.staging().impactor.pos;
    const Published first = e.published();
    CHECK(!first.params.custom);

    e.post([](Engine& g) { g.setAiming(true); });
    r.frames(3);
    float x = 0, y = 0, depth = 0;
    CHECK(e.camera().matrices().project(toFloat(e.staging().impactor.pos), x, y, depth));
    e.post([=](Engine& g) { g.touchDown(x, y); });
    r.step();
    for (int i = 1; i <= 5; ++i) {
        e.post([=](Engine& g) { g.touchMove(x + 6.0f * float(i), y - 4.0f * float(i)); });
        r.step();
    }
    e.post([](Engine& g) { g.touchUp(0, 0); });
    r.frames(6);
    const Published pulled = e.published();
    CHECK(pulled.params.custom);
    CHECK_LT(length(e.staging().impactor.pos - start), 1e-3);  // pulling sets the speed, not the place
    const Vec3f v = pulled.params.customVel;
    std::printf("    pulled to %.2f %.2f %.2f code units, %s\n", v.x, v.y, v.z, pulled.hits ? "hits" : "misses");
    CHECK(length(v) > 0.05f);

    // The other tool carries Theia itself.
    e.post([](Engine& g) { g.setAimTool(AimTool::Move); });
    r.step();
    CHECK(e.camera().matrices().project(toFloat(e.staging().impactor.pos), x, y, depth));
    e.post([=](Engine& g) {
        g.touchDown(x, y);
        g.touchMove(x + 30, y);
        g.touchUp(0, 0);
    });
    r.frames(6);
    CHECK(length(e.staging().impactor.pos - start) > 0.1);

    // An aimed run launches like any other, and settings are locked while it goes.
    e.post([](Engine& g) { g.setAiming(false); });
    r.launch();
    const ImpactParams aimed = e.published().params;
    e.post([](Engine& g) { g.setParams(angled(3)); });
    CHECK(r.runTo(0.1));
    CHECK(e.published().params.custom == aimed.custom);
    CHECK(e.published().params.angleDeg == aimed.angleDeg);
    r.done();
}

TEST("engine/a window can come, change size and go") {
    Engine e(Rig::options(1e6));
    const bool ok = e.init({VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME}, true);
    CHECK(ok);
    if (!ok) return;
    const auto create = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(
        vkGetInstanceProcAddr(e.device().instance(), "vkCreateHeadlessSurfaceEXT"));
    auto surface = [&] {
        const VkHeadlessSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
        VkSurfaceKHR s = VK_NULL_HANDLE;
        CHECK(create(e.device().instance(), &ci, nullptr, &s) == VK_SUCCESS);
        return s;
    };
    double now = 1;
    auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) e.frame(now += 0.02);
    };
    frames(2);  // nothing to draw into yet
    e.attachSurface(surface(), 320, 240, 1.0f);
    frames(8);
    e.resize(500, 200, 1.5f);  // unfolded
    frames(8);
    e.detachSurface();  // in the background
    frames(3);
    e.attachSurface(surface(), 240, 320, 1.0f);
    e.post([](Engine& g) { g.start(); });
    for (int i = 0; i < 400 && e.mode() != RunMode::Running; ++i) frames(1);
    CHECK(e.mode() == RunMode::Running);
    frames(20);
    CHECK(e.frameClock().hours > 0);
    CHECK(e.published().failure.empty());
    CHECK(e.device().validationErrors() == 0);
}

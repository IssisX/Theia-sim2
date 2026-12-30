// The engine as the app drives it: launch, recording, replay, branching, slingshot and windows.
#include <bit>
#include <filesystem>
#include <unistd.h>

#include "core/snapshot.h"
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

    explicit Rig(double solverMs = 1e6, double frameTime_ = 0.05) : Rig(options(solverMs), 320, 240) { frameTime = frameTime_; }
    Rig(const Engine::Options& o, uint32_t width, uint32_t height) : engine(o), frameTime(0.05) {
        ok = engine.init({}, false);
        if (!ok) std::printf("    %s\n", engine.error().c_str());
        CHECK(ok);
        if (ok) engine.attachOffscreen(width, height, 1.0f);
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
    // The camera goes to where it wants to be and stands still there. By itself it glides on by a millionth for a long time, and that
    // is enough for a rock to hide what is behind it in one dot more or less.
    void arrive() {
        frames(400);
        engine.post([](Engine& e) { e.snap(CameraSnap::Manual); });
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

    checkSameRecording(a.engine.recorder(), b.engine.recorder(), 25);
    CHECK(a.engine.bookmarks().size() == 1 && b.engine.bookmarks().size() == 1);
    if (!a.engine.bookmarks().empty() && !b.engine.bookmarks().empty())
        CHECK(a.engine.bookmarks()[0].time == b.engine.bookmarks()[0].time);
    a.done();
    b.done();
}

// The app keeps to the user's own choice until it hears that the engine has it: that can take seconds at the first start.
TEST("engine/what it says about the settings tells how many commands were done by then") {
    Rig r;
    Engine& e = r.engine;
    const uint64_t first = e.post([](Engine& g) { g.setParams(angled(12)); });
    const uint64_t second = e.post([](Engine& g) { g.setParams(angled(70)); });
    CHECK(second == first + 1 && e.published().heard < first);
    r.frames(5);
    CHECK(e.published().heard == second && e.published().params.angleDeg == 70);
    r.done();
}

TEST("engine/the shock engine can take over in the middle of a run, and what is saved knows it") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(0.85));  // in the hit
    const double before = r.telemetry().energyDriftPct, at = units::hours(e.recorder().endTime());
    ImpactParams p = angled(12);  // of all this only the engine counts now
    p.shockEngine = true;
    e.post([](Engine& g) { g.pause(); });
    e.post([=](Engine& g) { g.setParams(p); });
    r.frames(3);
    const SavedRun early = e.capture();  // goes on with the shock engine, but has seen nothing of it yet
    CHECK(early.params.shockEngine && e.published().telemetry.shockShare == 0);
    CHECK(early.moments.back().state.engines == ENGINE_USUAL);
    e.post([](Engine& g) { g.resume(); });
    CHECK(r.runTo(at + 0.6));
    CHECK(e.published().telemetry.shockShare == 2);
    const double after = r.telemetry().energyDriftPct;
    CHECK(e.published().params.shockEngine && e.published().params.angleDeg == 45);
    std::printf("    energy drift %.4f %%, then %.4f %%\n", before, after);
    CHECK_LT(std::abs(after - before), 0.1);
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    CHECK(e.capture().params.shockEngine);
    e.post([](Engine& g) { g.setParams(angled(45)); });  // and back
    e.post([](Engine& g) { g.resume(); });
    CHECK(r.runTo(at + 0.9));
    CHECK(!e.published().params.shockEngine && e.published().telemetry.shockShare == 2);
    CHECK_LT(std::abs(r.telemetry().energyDriftPct - after), 0.1);
    e.post([](Engine& g) { g.scrubTo(0.5); });  // before the first switch, and on from there
    e.post([](Engine& g) { g.branchHere(); });
    r.frames(3);
    CHECK(r.runTo(0.7));
    CHECK(e.recorder().endTime() < units::fromHours(0.8) && e.published().telemetry.shockShare == 0);
    r.done();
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
    const uint32_t hits = e.frameClock().hits;
    e.post([](Engine& g) { g.replay(2.0f); });
    r.frames(1);
    double from = e.frameClock().hours;
    r.frames(10);
    CHECK_NEAR(e.frameClock().hours - from, 10 * r.frameTime * 0.4, 1e-6);
    CHECK(e.frameClock().hits == hits);
    CHECK(r.until([&] { return e.frameClock().hours > impactHours + 0.02; }, 200));
    CHECK(e.frameClock().hits == hits + 1);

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

namespace {

// What a user would compare by eye: the same moment seen from above, whatever the camera did before.
std::vector<uint8_t> seenFromAbove(Rig& r, double hours) {
    r.engine.post([=](Engine& e) {
        e.snap(CameraSnap::Top);
        e.scrubTo(hours);
    });
    r.frames(400);  // the camera takes its time, and sharp mountains show the last hundredth of a dot
    return r.engine.readPixels();
}

double meanDifference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i) sum += std::abs(int(a[i]) - int(b[i]));
    return a.size() == b.size() ? sum / double(a.size()) : 255;
}

// In how many dots two pictures of the same size are more than `off` steps of 255 apart, in any color.
size_t dotsApart(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, int off) {
    size_t n = 0;
    const auto apart = [&](size_t i) { return std::abs(int(a[i]) - int(b[i])) > off; };
    for (size_t i = 0; i < a.size(); i += 4) n += apart(i) || apart(i + 1) || apart(i + 2) || apart(i + 3);
    return n;
}

// The same moment in the same look, drawn twice. Two balls can lie at exactly the same depth in a dot, and which one
// shows there is up to the order the GPU lists them in, which is never the same. With its glow that is a hundred dots.
// `off`: by how many steps in 255 a color may be off and still count as the same.
bool samePicture(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, int off = 0) {
    return a.size() == b.size() && dotsApart(a, b, off) < a.size() / 4 / 100;
}

// Is all as `before`, now that something else was shown and is off again? What stays behind of it, be it only its glow, is in every
// look from then on. The other one of two balls at the same depth is not, and where it hides white-hot vapor that alone can change
// thousands of dots. So the best of a few looks counts, and that one has to fit closely.
template <class Shows> bool backAgain(const std::vector<uint8_t>& before, Shows shows) {
    size_t least = before.size();
    for (int i = 0; i < 8 && least >= before.size() / 4 / 1000; ++i) least = std::min(least, dotsApart(before, shows(), 1));
    if (least < before.size() / 4 / 1000) return true;
    std::printf("    %zu of %zu dots are not as before\n", least, before.size() / 4);
    return false;
}

// Out of the engine, through a file that is gone before the run is used, as if the app had been closed in between.
SavedRun throughFile(Rig& r) {
    SavedRun run;
    r.engine.post([&](Engine& e) { run = e.capture(); });
    r.step();
    CHECK(!run.moments.empty());
    const std::string path = (std::filesystem::temp_directory_path() / ("theia-engine-test-" + std::to_string(getpid()) + ".run")).string();  // others may run side by side
    std::atomic<float> progress;
    CHECK(writeRun(path, std::move(run), progress) == RunFile::Ok);
    CHECK(readRun(path, run) == RunFile::Ok);
    std::filesystem::remove(path);
    return run;
}

void open(Rig& r, const SavedRun& run) {
    r.engine.post([=](Engine& e) { e.open(run); });
    r.step();
}

}  // namespace

TEST("engine/going on from the middle of a hit takes back what came later and counts it once") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.0));
    auto blasts = [&] {
        std::vector<Blast> b;
        e.post([&](Engine& g) { b = g.capture(false).blasts; });
        r.step();
        return b;
    };
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    const std::vector<Blast> first = blasts();
    CHECK(first.size() == 1);
    if (first.size() != 1) return;
    std::printf("    a blast from %.3f h, strongest at %.3f h\n", units::hours(first[0].time), units::hours(first[0].peak));
    size_t rising = 0;
    for (size_t i = 0; i < e.recorder().size(); ++i) {
        const Snapshot& s = e.recorder()[i];
        rising += s.time > first[0].time && s.time < first[0].peak;
        CHECK(s.pinned == (s.time >= first[0].time - 0.15 && s.time < first[0].time + 1.0));
    }
    // On its way up, at its peak, and well before it began. The first time the run comes from a file.
    open(r, throughFile(r));
    for (const double at : {0.5 * (first[0].time + first[0].peak), first[0].peak, first[0].time - 0.3}) {
        e.post([=](Engine& g) { g.scrubTo(units::hours(at)); });
        r.frames(2);
        e.post([](Engine& g) { g.branchHere(); });
        std::vector<Blast> now = blasts();
        const double from = e.recorder().endTime();
        CHECK(now.size() == (at > first[0].time));
        for (const Blast& b : now) CHECK(b.time < from && b.peak <= from);
        CHECK(r.runTo(1.0));
        now = blasts();
        CHECK(now.size() == 1);
        if (now.empty()) return;
        std::printf("    on from %.3f h: %zu, from %.3f h, strongest at %.3f h, %.3f of the first power\n", units::hours(from), now.size(),
                    units::hours(now[0].time), units::hours(now[0].peak), now[0].power / first[0].power);
        CHECK_NEAR(now[0].time, first[0].time, 0.03);
        CHECK_NEAR(now[0].power, first[0].power, 0.2 * first[0].power);
        for (size_t i = 0; i < e.recorder().size(); ++i) CHECK(now[0].power >= e.recorder()[i].state.frontPower);
    }
    std::printf("    %zu moments on the way up\n", rising);
    CHECK(rising > 0);
    r.done();
}

TEST("engine/every hit is felt and heard once, live and in a replay, and the fronts behind it as long as they last") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    std::vector<FrameClock> shown;
    CHECK(r.until([&] {
        shown.push_back(e.frameClock());
        return shown.back().endHours >= 1.0;
    }));
    const FrameClock live = shown.back();
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    CHECK(e.frameClock().force == 0);
    SavedRun run = throughFile(r);
    CHECK(run.blasts.size() == 1 && run.bookmarks.size() == 1);
    if (run.blasts.empty() || run.bookmarks.empty()) return;
    const double hit = units::hours(run.blasts[0].time);
    double felt = -1, before = 0, after = 0;
    for (const FrameClock& c : shown) {
        if (felt < 0 && c.hits > 0) felt = c.hours;
        double& most = c.hours < hit - 0.02 ? before : after;
        most = std::max(most, c.force);
    }
    std::printf("    felt at %.3f h with %.2f, the blast is at %.3f h. Force %.3f before it, %.2f after\n", felt, live.strength[0], hit,
                before, after);
    CHECK(live.hits == 1);
    CHECK_NEAR(felt, hit, 0.05);
    CHECK(live.strength[0] > 0.45 && before < 0.1 && after > 0.5);

    // A piece that came down softly before that, too softly for a front.
    ImpactEvent soft = run.bookmarks[0];
    soft.type = ImpactEvent::Type::Recollision;
    soft.time = run.blasts[0].time - 1.0;
    soft.power = 0.25 * run.shockScale;
    run.bookmarks.insert(run.bookmarks.begin(), soft);
    open(r, run);
    for (const float speed : {4.0f, -4.0f}) {
        e.post([=](Engine& g) {
            g.scrubTo(speed > 0 ? 0.0 : 1.0);
            g.replay(speed);
        });
        std::vector<double> strengths;
        double most = 0;
        for (uint32_t seen = e.frameClock().hits; r.step() || true;) {
            const FrameClock c = e.frameClock();
            for (; seen != c.hits; ++seen) strengths.push_back(c.strength[seen % c.strength.size()]);
            most = std::max(most, c.force);
            if (speed > 0 ? c.hours >= c.endHours : c.hours <= 0) break;
        }
        r.frames(2);
        CHECK(e.frameClock().force == 0);
        CHECK(strengths.size() == 2);
        if (strengths.size() != 2) return;
        if (speed < 0) std::swap(strengths[0], strengths[1]);
        std::printf("    at %+.0fx: %.2f for the soft one, %.2f for the hit, force up to %.2f\n", speed, strengths[0], strengths[1], most);
        CHECK_NEAR(strengths[0], 0.3, 1e-6);
        CHECK(strengths[1] > 0.45 && most > 0.5);
    }

    // Two that are so close that one picture passes both.
    Blast second = run.blasts[0];
    second.time += 0.05;
    second.power *= 0.25;
    run.blasts.push_back(second);
    for (Snapshot& s : run.moments)
        if (s.time > second.time) s.watch.count = 2, s.watch.last = second;
    run.bookmarks.erase(run.bookmarks.begin());
    open(r, run);
    const FrameClock earlier = e.frameClock();
    e.post([=](Engine& g) {
        g.scrubTo(hit);
        g.replay(4.0f);
    });
    r.step();
    const FrameClock c = e.frameClock();
    std::printf("    one picture later: %u hits, %.2f and %.2f\n", c.hits - earlier.hits, c.strength[earlier.hits % 4],
                c.strength[(earlier.hits + 1) % 4]);
    CHECK(c.hits == earlier.hits + 2);
    CHECK_NEAR(c.strength[(earlier.hits + 1) % 4], 0.5 * c.strength[earlier.hits % 4], 1e-6);
    r.done();
}

TEST("engine/a saved run opens as it was left, whatever the app was doing, and goes on") {
    Rig a;
    a.engine.post([](Engine& e) { e.setParams(angled(40)); });
    a.launch();
    CHECK(a.runTo(1.0));
    a.engine.post([](Engine& e) { e.pause(); });
    a.frames(3);
    const SavedRun run = throughFile(a);
    const Published left = a.engine.published();
    const double end = left.result.hours;
    const size_t moments = a.engine.recorder().size();
    CHECK(end >= 1.0 && left.telemetry.mode == RunMode::Paused && a.engine.bookmarks().size() == 1);
    CHECK_NEAR(left.telemetry.endHours, end, 1e-9);  // what was saved ends where the run stands
    const std::vector<uint8_t> middle = seenFromAbove(a, 0.65), after = seenFromAbove(a, 0.9);
    CHECK(meanDifference(middle, after) > 1);

    auto check = [&](Rig& r, const char* where) {
        const Published p = r.engine.published();
        const Telemetry &t = p.telemetry, &l = left.telemetry;
        CHECK(t.mode == RunMode::Paused && !t.playing);
        CHECK_NEAR(t.hours, end, 1e-9);
        CHECK_NEAR(t.endHours, end, 1e-9);
        CHECK_NEAR(p.result.hours, end, 1e-9);
        CHECK(t.particles == kParticles && p.params.particleCount == kParticles && p.params.angleDeg == 40);
        CHECK(r.engine.recorder().size() == moments && p.bookmarks.size() == 1 && p.bodies.size() == left.bodies.size());
        CHECK(t.outcome.diskMassLunar == l.outcome.diskMassLunar && p.result.peakTempK == left.result.peakTempK);
        CHECK(t.energyDriftPct == left.result.energyDriftPct);
        r.frames(30);  // paused: the solver has taken the particles in, and nothing moves
        const Published q = r.engine.published();
        CHECK_NEAR(q.telemetry.hours, end, 1e-6);
        CHECK_NEAR(q.telemetry.energyDriftPct, l.energyDriftPct, 0.02);
        CHECK_NEAR(q.telemetry.maxSpeedKms, l.maxSpeedKms, 0.05);
        const double d1 = meanDifference(seenFromAbove(r, 0.65), middle), d2 = meanDifference(seenFromAbove(r, 0.9), after);
        std::printf("    %s: the pictures differ by %.4f and %.4f of 255 on average\n", where, d1, d2);
        // Two rocks can lie at the same depth in a dot. Another moment differs by more than 1.
        CHECK_LT(d1, 0.1);
        CHECK_LT(d2, 0.1);
        r.engine.post([](Engine& e) { e.goLive(); });
        r.frames(3);
        CHECK(r.engine.mode() == RunMode::Paused);
        CHECK_NEAR(r.engine.frameClock().hours, end, 1e-6);
        const SavedRun again = throughFile(r);  // saved once more without going on: the same run
        CHECK(again.moments.size() == run.moments.size() && again.moments.back().time == run.moments.back().time);
    };

    // In the same app, back at the start with other settings.
    a.engine.post([](Engine& e) { e.reset(); });
    a.step();
    a.engine.post([](Engine& e) { e.setParams(angled(10)); });
    a.frames(3);
    CHECK(a.engine.mode() == RunMode::Staged);
    open(a, run);
    check(a, "after a reset");

    // In the middle of another run, with another number of particles.
    Rig b;
    b.engine.post([](Engine& e) {
        ImpactParams p = angled(20);
        p.particleCount = 2 * kParticles;
        e.setParams(p);
    });
    b.launch();
    CHECK(b.runTo(0.05));
    CHECK(b.telemetry().particles == 2 * kParticles);
    open(b, run);
    check(b, "over another run");

    // It goes on like any run: no second first impact, the books still balance, one recording.
    const double drift = left.telemetry.energyDriftPct;
    b.engine.post([](Engine& e) { e.resume(); });
    CHECK(b.runTo(end + 0.6));
    b.engine.post([](Engine& e) { e.pause(); });
    b.frames(3);
    b.engine.waitForAnalysis();
    const Telemetry on = b.telemetry();
    std::printf("    from %.2f h to %.2f h, energy drift %.4f %% then %.4f %%\n", end, on.endHours, drift, on.energyDriftPct);
    CHECK_LT(std::abs(on.energyDriftPct - drift), 0.1);
    size_t impacts = 0;
    for (const ImpactEvent& e : b.engine.bookmarks()) impacts += e.type == ImpactEvent::Type::PeakImpact;
    CHECK(impacts == 1);
    const Recorder& r = b.engine.recorder();
    CHECK(r.size() > moments + 10 && r.startTime() == 0);
    for (size_t i = 1; i < r.size(); ++i) CHECK(r[i].time > r[i - 1].time);

    // Saved again, now from its old file and new moments, and while an earlier moment is shown.
    b.engine.post([](Engine& e) { e.scrubTo(0.8); });
    b.frames(3);
    open(a, throughFile(b));
    CHECK(a.engine.mode() == RunMode::Replay);
    CHECK_NEAR(a.engine.published().telemetry.hours, 0.8, 1e-6);
    CHECK(a.engine.recorder().size() == r.size());
    CHECK_NEAR(a.engine.recorder().endTime(), r.endTime(), 1e-9);
    a.engine.post([](Engine& e) { e.branchHere(); });
    CHECK(a.runTo(0.95));
    CHECK_LT(std::abs(a.telemetry().energyDriftPct), 0.3);

    a.engine.post([](Engine& e) { e.reset(); });
    a.launch();
    CHECK(a.runTo(0.05));
    a.done();
    b.done();
}

TEST("engine/measured rock is settled with the start, and replay and saved runs go by it") {
    Rig r;
    Engine& e = r.engine;
    ImpactParams usual = angled(20), measured = usual;
    usual.velocity = measured.velocity = 2.5f;  // fast enough for some of it to boil
    measured.measuredRock = true;
    e.post([=](Engine& g) { g.setOverlays(0); g.setParams(measured); });
    r.launch();
    CHECK(r.runTo(0.1));
    e.post([=](Engine& g) { g.setParams(usual); });  // too late for this one
    CHECK(r.runTo(0.2));

    // The solver and the recording say the same about a moment, so the colors do not change with where it comes from. Shortly
    // before the hit, when nothing flashes: what is compared is whose temperatures and phases are shown. (The camera makes
    // room for the replay's controls, so the two pictures are not framed alike.)
    const std::array<uint32_t, 2> modes = {0, 3};  // by temperature, by phase
    const auto seen = [](Rig& q, uint32_t mode, double hours) {
        q.engine.post([=](Engine& g) {
            g.pause();
            g.setOverlays(0);
            g.setViewMode(mode);
            g.snap(CameraSnap::Top);
            if (hours < 0) g.goLive();
            else g.scrubTo(hours);
        });
        q.frames(150);
        return q.engine.readPixels();
    };
    const auto color = [](const std::vector<uint8_t>& picture) {  // the mean one of everything that is not black
        std::array<double, 3> sum{};
        double lit = 0;
        for (size_t i = 0; i + 3 < picture.size(); i += 4) {
            if (picture[i] + picture[i + 1] + picture[i + 2] < 60) continue;
            for (size_t c = 0; c < 3; ++c) sum[c] += picture[i + c];
            lit += 1;
        }
        for (double& c : sum) c /= std::max(lit, 1.0);
        return sum;
    };
    const auto apart = [](const std::array<double, 3>& x, const std::array<double, 3>& y) {
        return std::hypot(x[0] - y[0], x[1] - y[1], x[2] - y[2]);
    };
    std::vector<std::vector<uint8_t>> live, recorded;
    for (uint32_t mode : modes) live.push_back(seen(r, mode, -1));
    const double shown = e.frameClock().hours;
    for (uint32_t mode : modes) recorded.push_back(seen(r, mode, shown));

    e.post([](Engine& g) { g.goLive(); g.resume(); });
    CHECK(r.runTo(0.8));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    const Telemetry t = r.telemetry();
    std::printf("    %.1f %% vapor, %.0f %% melt, energy drift %.3f %%\n", t.vaporPct, t.meltPct, t.energyDriftPct);
    CHECK(e.published().params.measuredRock && t.vaporPct > 0.1 && t.meltPct > 20 && std::abs(t.energyDriftPct) < 1);

    const SavedRun run = throughFile(r);
    CHECK(run.params.measuredRock);
    SavedRun mistaken = run;
    mistaken.params.measuredRock = false;
    Rig b;
    for (size_t k = 0; k < modes.size(); ++k) {
        open(b, run);
        const auto saved = seen(b, modes[k], shown);
        open(b, mistaken);
        const auto wrong = seen(b, modes[k], shown);
        const double same = apart(color(live[k]), color(recorded[k])), other = apart(color(live[k]), color(wrong));
        std::printf("    colors at %.2f h against the solver's: recorded %.2f, as if it was the usual rock %.2f of 255. Saved %.3f\n", shown,
                    same, other, meanDifference(recorded[k], saved));
        CHECK_LT(meanDifference(recorded[k], saved), 0.1);
        CHECK_LT(5 * same, other);
    }

    // And it goes on with it, like the run that never stopped.
    open(b, run);
    const double at = units::hours(b.engine.recorder().endTime());
    for (Rig* q : {&r, &b}) {
        q->engine.post([](Engine& g) { g.goLive(); g.resume(); });
        CHECK(q->runTo(at + 0.3) && q->engine.published().params.measuredRock);
    }
    std::printf("    energy drift %.3f %% then %.3f %%, never stopped %.3f %%\n", t.energyDriftPct, b.telemetry().energyDriftPct,
                r.telemetry().energyDriftPct);
    CHECK_LT(std::abs(b.telemetry().energyDriftPct - r.telemetry().energyDriftPct), 0.1);
    r.done();
    b.done();
}

TEST("engine/two small worlds are weighed and timed as what they are, hit without a shock front, and leave nothing behind") {
    Rig r;
    Engine& e = r.engine;
    e.post([](Engine& g) {
        ImpactParams p = angled(45);
        p.totalMass = kSmallMass;
        p.velocity = 1.0f;
        p.massRatio = 0.2f;
        p.shockEngine = true;  // the switch stays as it is, but does nothing here
        g.setParams(p);
    });
    r.launch();
    r.frames(5);
    const Published start = e.published();
    CHECK(start.params.small());
    CHECK(start.bodies.size() == 2);
    if (start.bodies.size() != 2) return;
    const double both = start.bodies[0].mass + start.bodies[1].mass;
    std::printf("    %.4f lunar masses, %.0f and %.0f miles in radius, hit at %.2f km/s\n", both / units::kLunarMass,
                start.bodies[0].radius / units::kMile, start.bodies[1].radius / units::kMile, start.impactSpeedKms);
    CHECK_NEAR(both / kSmallMass, 1.0, 1e-3);
    CHECK_NEAR(start.bodies[1].mass / both, 0.2, 1e-3);
    CHECK(start.bodies[0].radius / units::kMile > 450 && start.bodies[0].radius / units::kMile < 600);
    CHECK_NEAR(start.impactSpeedKms, 1.10, 0.02);
    CHECK(r.runTo(1.6));
    r.frames(5);
    const Published after = e.published();
    const FrameClock clock = e.frameClock();
    std::printf("    %zu hits in the list, %u felt with %.2f; energy off by %.3f %%, hottest %.0f K\n", after.bookmarks.size(), clock.hits,
                clock.strength[0], after.telemetry.energyDriftPct, after.telemetry.outcome.peakTempK);
    CHECK(after.bookmarks.size() == 1 && clock.hits == 1 && clock.force == 0);
    CHECK_LT(std::abs(after.telemetry.energyDriftPct), 0.5);
    CHECK_LT(after.telemetry.outcome.peakTempK, 2500);

    // The usual crash after it is the usual crash.
    e.post([](Engine& g) {
        g.reset();
        g.setParams(angled(45));
    });
    r.frames(3);
    CHECK(e.mode() == RunMode::Staged);
    r.launch();
    CHECK(r.runTo(0.85));
    e.waitForAnalysis();
    Rig usual;
    usual.launch();
    CHECK(usual.runTo(0.85));
    usual.engine.waitForAnalysis();
    checkSameRecording(r.engine.recorder(), usual.engine.recorder(), 25);
    r.done();
    usual.done();
}

TEST("engine/a run of small worlds opens among usual ones and the other way around, with as many particles") {
    auto crash = [](bool small, double hours) {
        Rig r;
        r.engine.post([small](Engine& e) {
            ImpactParams p = angled(45);
            if (small) p.totalMass = kSmallMass;
            e.setParams(p);
        });
        r.launch();
        CHECK(r.runTo(hours));
        return throughFile(r);
    };
    const SavedRun usual = crash(false, 0.3), small = crash(true, 0.3);
    Rig r;
    r.frames(3);
    for (const SavedRun* run : {&small, &usual, &small}) {
        open(r, *run);
        r.frames(5);
        const Published p = r.engine.published();
        double lunar = 0;
        for (const Clump& c : p.bodies) lunar += c.mass / units::kLunarMass;
        const double end = r.engine.recorder().endTime(), both = double(run->params.totalMass) / units::kLunarMass;
        std::printf("    %.3f lunar masses, energy off by %.3f %%", lunar, p.telemetry.energyDriftPct);
        CHECK(p.params.small() == run->params.small());
        CHECK_NEAR(lunar / both, 1.0, 0.01);
        r.engine.post([](Engine& e) { e.resume(); });
        CHECK(r.until([&] { return r.engine.recorder().endTime() > end + units::fromHours(0.2); }));
        r.engine.post([](Engine& e) { e.pause(); });
        r.frames(5);
        const Published q = r.engine.published();
        std::printf(", %.3f %% after going on\n", q.telemetry.energyDriftPct);
        CHECK_LT(std::abs(q.telemetry.energyDriftPct), 0.3);
        CHECK(q.bodies.size() == 2);
    }
    r.done();
}

// Without the stress in their rock they would first give way, and be tens of times farther off within minutes.
TEST("engine/small worlds go on from a branch and from a file as the run that never stopped") {
    Rig r;
    r.engine.post([](Engine& e) {
        ImpactParams p = angled(45);
        p.totalMass = kSmallMass;
        p.velocity = 1.0f;
        e.setParams(p);
    });
    r.launch();
    CHECK(r.runTo(1.5));
    const SavedRun saved = throughFile(r);
    const double from = r.engine.recorder().endTime();
    r.engine.post([](Engine& e) { e.resume(); });
    CHECK(r.runTo(1.7));
    const SavedRun whole = throughFile(r);
    CHECK(whole.moments.back().time > from && whole.params.small());

    // How far particles are from where they were in the whole run, root of the mean square.
    auto apart = [&](Rig& of) {
        const Recorder& now = of.engine.recorder();
        const Snapshot& at = now[now.size() - 1];
        size_t b = 1;
        while (b + 1 < whole.moments.size() && whole.moments[b].time < at.time) ++b;
        const Snapshot *ends[] = {&whole.moments[b - 1], &whole.moments[b]};
        ParticleFrame f[2], here;
        for (int k = 0; k < 2; ++k) decodeSnapshot({ends[k]->words.get(), size_t(kParticles) * SNAPSHOT_WORDS}, f[k]);
        decodeSnapshot({at.words.get(), size_t(kParticles) * SNAPSHOT_WORDS}, here);
        const double span = ends[1]->time - ends[0]->time, t = (at.time - ends[0]->time) / span, t2 = t * t, t3 = t2 * t;
        double sum = 0;
        for (size_t i = 0; i < kParticles; ++i) {
            const Vec3d was = toDouble(f[0].pos[i]) * (2 * t3 - 3 * t2 + 1) + toDouble(f[0].vel[i]) * ((t3 - 2 * t2 + t) * span) +
                              toDouble(f[1].pos[i]) * (3 * t2 - 2 * t3) + toDouble(f[1].vel[i]) * ((t3 - t2) * span);
            const Vec3d off = toDouble(here.pos[i]) - was;
            sum += dot(off, off);
        }
        std::printf("    %.2f h after %.2f h: %.1e of 500 miles off\n", units::hours(at.time - from), units::hours(from), std::sqrt(sum / kParticles));
        return std::sqrt(sum / kParticles);
    };
    r.engine.post([=](Engine& e) { e.scrubTo(units::hours(from)); });
    r.frames(2);
    r.engine.post([](Engine& e) { e.branchHere(); });
    r.step();
    CHECK(r.engine.recorder().endTime() < from + 1e-6);
    CHECK(r.runTo(1.65));
    CHECK_LT(apart(r), 1e-3);

    Rig other;
    open(other, saved);
    other.engine.post([](Engine& e) { e.resume(); });
    CHECK(other.runTo(1.65));
    CHECK_LT(apart(other), 1e-3);
    r.done();
    other.done();
}

// Nothing happens on their way through empty space, so nobody has to wait for it. On a phone with 250,000 particles the solver
// alone would take minutes for that.
TEST("engine/small worlds are at their crash in seconds, evenly, also when a run goes on from the middle of their way") {
    constexpr double kFrameTime = 1.0 / 60;
    Rig r(4, kFrameTime);  // so little time for the solver in each picture that it cannot keep up
    r.engine.post([](Engine& e) {
        ImpactParams p = angled(27);
        p.totalMass = kSmallMass;
        p.velocity = 0.89f;
        p.massRatio = 0.2f;
        p.targetSpin = 5;
        e.setParams(p);
        e.setSpeed(1000);
    });
    // Seconds until this moment is in the picture, and by how much code time that moves on in one frame at most.
    double most = 0;
    auto shown = [&](Rig& of, double hours) {
        int frames = 0;
        for (double was = of.engine.frameClock().hours; was < hours && frames < 6000; ++frames) {
            of.step();
            const double now = of.engine.frameClock().hours;
            CHECK(now >= was);
            most = std::max(most, now - was);
            was = now;
        }
        return frames * kFrameTime;
    };
    // How far the middles of the two are apart, by the recording.
    auto apart = [](const Rig& of, double hours) {
        const Recorder& rec = of.engine.recorder();
        const Recorder::Bracket k = rec.bracket(units::fromHours(hours));
        double d[2];
        for (int e = 0; e < 2; ++e) {
            const Snapshot& at = rec[e ? k.b : k.a];
            ParticleFrame f;
            decodeSnapshot({at.words.get(), size_t(kParticles) * SNAPSHOT_WORDS}, f);
            const size_t first = size_t(std::lround(kParticles * 0.8));  // those of the bigger one come first
            Vec3d sum[2];
            for (size_t i = 0; i < kParticles; ++i) sum[i >= first] += toDouble(f.pos[i]);
            d[e] = length(sum[0] / double(first) - sum[1] / double(kParticles - first));
        }
        return std::lerp(d[0], d[1], k.fraction);
    };
    r.launch();
    const double way = shown(r, 0.9);
    std::printf("    %.1f s until shortly before they touch, at most %.4f h in one picture\n", way, most);
    CHECK(way > 2 && way < 8);
    CHECK_LT(most, 0.01);
    CHECK(r.runTo(1.25));
    r.engine.waitForAnalysis();
    r.frames(10);
    CHECK_LT(std::abs(r.engine.published().telemetry.energyDriftPct), 0.3);
    CHECK(r.engine.bookmarks().size() == 1);
    const double whole = apart(r, 0.8);

    // From the middle of the way: in the same run, and in one that comes from a file.
    r.engine.post([](Engine& e) { e.scrubTo(0.4); });
    r.frames(2);
    r.engine.post([](Engine& e) { e.branchHere(); });
    r.step();
    CHECK(r.engine.recorder().endTime() < units::fromHours(0.45));
    const SavedRun half = throughFile(r);
    r.engine.post([](Engine& e) { e.resume(); });
    const double again = shown(r, 0.9);
    Rig other(4, kFrameTime);
    open(other, half);
    other.engine.post([](Engine& e) { e.setSpeed(1000); e.resume(); });
    const double opened = shown(other, 0.9);
    std::printf("    from the middle %.1f s, from a file %.1f s; apart by %.5f, %.5f and %.5f then\n", again, opened, whole, apart(r, 0.8), apart(other, 0.8));
    CHECK(again < way && opened < way);
    CHECK_LT(most, 0.01);
    CHECK_NEAR(apart(r, 0.8) / whole, 1.0, 1e-3);
    CHECK_NEAR(apart(other, 0.8) / whole, 1.0, 1e-3);

    // They fly on from where they are found and as fast, not from where they would have been told to be: here with a push upward
    // that nobody foretold. The fastest matter is what the turning takes along with the flight.
    SavedRun pushed = half;
    Snapshot& last = pushed.moments.back();
    auto packed = [](float x) { return std::abs(x) < 1e-4f ? 0u : (((std::bit_cast<uint32_t>(x) & 0x7FFFFFFFu) >> 13) - (112u << 10)) | (x < 0 ? 0x8000u : 0u); };
    for (size_t i = 0; i < kParticles; ++i) {
        uint32_t& w = last.words[i * SNAPSHOT_WORDS + 3];
        w = (w & 0xFFFF0000u) | packed(halfToFloat(w & 0xFFFFu) + (i < size_t(std::lround(kParticles * 0.8)) ? -0.02f : 0.08f));
    }
    const double begun = last.time;
    open(other, pushed);
    other.engine.post([](Engine& e) { e.resume(); });
    CHECK(other.runTo(0.7));
    const Recorder& rec = other.engine.recorder();
    const Snapshot& there = rec[rec.size() - 1];
    ParticleFrame f;
    decodeSnapshot({there.words.get(), size_t(kParticles) * SNAPSHOT_WORDS}, f);
    double height = 0, fastest = 0;
    for (size_t i = size_t(std::lround(kParticles * 0.8)); i < kParticles; ++i) height += f.pos[i].z / (kParticles * 0.2);
    for (const Vec3f& v : f.vel) fastest = std::max(fastest, double(length(v)));
    std::printf("    pushed up by %.4f of the way that takes, the fastest at %.4f, told %.4f\n", height / (0.08 * (there.time - begun)), fastest, there.state.maxSpeed);
    CHECK_NEAR(height / (0.08 * (there.time - begun)), 0.95, 0.06);  // the other one pulls it back a little
    CHECK_NEAR(there.state.maxSpeed / fastest, 1.0, 0.02);
    r.done();
    other.done();
}

TEST("engine/saving does not change the run, and there is nothing to save before the start") {
    Rig a;
    a.launch();
    CHECK(a.runTo(0.85));
    a.engine.waitForAnalysis();

    Rig b(25.0, 0.017);
    SavedRun run;
    b.engine.post([&](Engine& e) { run = e.capture(); });
    b.step();
    CHECK(run.moments.empty());
    b.engine.post([](Engine& e) { e.open({}); });
    b.step();
    CHECK(b.engine.mode() == RunMode::Staged);
    b.launch();
    size_t extra = 0;
    for (double at : {0.0, 0.2, 0.5}) {
        CHECK(b.runTo(at));
        b.frames(2);
        const size_t before = b.engine.recorder().size();
        run = b.engine.capture(false);  // only what is recorded: the GPU has nothing to do with it
        CHECK(run.moments.size() == before && b.engine.recorder().size() == before);
        b.engine.post([&](Engine& e) { run = e.capture(); });
        b.step();
        CHECK(b.engine.mode() == RunMode::Running);
        CHECK(run.moments.size() >= before && run.moments.back().time == b.engine.recorder().endTime());
        extra += run.moments.size() - before;
    }
    CHECK(b.runTo(0.85));
    b.engine.waitForAnalysis();
    const Recorder &r = a.engine.recorder(), &q = b.engine.recorder();
    size_t found = 0, different = 0;
    for (size_t i = 0; i < r.size(); ++i)
        for (size_t k = 0; k < q.size(); ++k)
            if (r[i].time == q[k].time) {
                ++found;
                different += std::memcmp(r[i].words.get(), q[k].words.get(), r.bytesPerSnapshot()) != 0;
            }
    std::printf("    %zu of %zu moments found again, %zu differ, %zu more from saving\n", found, r.size(), different, extra);
    CHECK(found + 1 >= r.size() && different == 0);
    CHECK(a.engine.bookmarks().size() == 1 && b.engine.bookmarks().size() == 1);
    a.done();
    b.done();
}

TEST("engine/a GPU that gives up ends a run, but what is recorded of it goes on elsewhere") {
    Rig a(25.0, 0.017);
    a.launch();
    CHECK(a.runTo(0.3));
    a.engine.device().done(VK_ERROR_DEVICE_LOST, "a test");
    CHECK(!a.step() && a.engine.mode() == RunMode::Paused);
    CHECK(!a.engine.published().failure.empty());
    const size_t moments = a.engine.recorder().size();
    const double end = a.engine.recorder().endTime();
    for (int i = 0; i < 5; ++i) CHECK(!a.step());
    const SavedRun run = throughFile(a);
    CHECK(run.moments.size() == moments && run.moments.back().time == end);

    Rig b;
    open(b, run);
    CHECK(b.engine.mode() == RunMode::Paused && b.engine.published().failure.empty());
    b.engine.post([](Engine& e) { e.resume(); });
    CHECK(b.runTo(0.6));
    CHECK_LT(std::abs(b.telemetry().energyDriftPct), 0.1);
    b.done();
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

// A launch by hand can turn the orbit around without moving a planet, and the spins have to follow.
TEST("engine/spins follow the orbit when a launch by hand turns around") {
    Rig r;
    Engine& e = r.engine;
    ImpactParams p;
    p.custom = true;
    p.customPos = {4.5f, 1.0f, 0.0f};
    p.targetSpin = 8.0f;
    double orbit[2] = {}, spin[2] = {}, launched[2] = {};
    for (int way = 0; way < 2; ++way) {
        p.customVel = {-0.9f, way ? -0.9f : 0.9f, 0.0f};
        e.post([p](Engine& g) { g.setParams(p); });
        r.frames(30);  // settled for the way before, only the velocity is new
    }
    for (int way = 1; way >= 0; --way) {
        p.customVel.y = way ? -0.9f : 0.9f;
        e.post([p](Engine& g) { g.setParams(p); });
        r.launch();
        const Staging s = e.staging();
        spin[way] = s.target.spin;
        orbit[way] = cross(s.impactor.pos - s.target.pos, s.impactor.vel - s.target.vel).z;
        CHECK(r.until([&] { return e.liveState().angZ != 0; }));
        launched[way] = e.liveState().angZ;
        CHECK_NEAR(std::abs(launched[way]) / s.angularMomentum, 1.0, 0.03);
        e.post([](Engine& g) { g.reset(); });
        r.step();
    }
    std::printf("    orbit %.3f and %.3f, Earth's spin %.3f and %.3f, launched %.4f and %.4f\n", orbit[0], orbit[1], spin[0],
                spin[1], launched[0], launched[1]);
    CHECK(orbit[0] > 0 && spin[0] > 0 && launched[0] > 0);
    CHECK(orbit[1] < 0 && spin[1] < 0 && launched[1] < 0);
    r.done();
}

TEST("engine/spinning planets turn before the start, and in the run they go on from there") {
    Engine::Options o = Rig::options(1e6);
    o.renderScale = 1;
    constexpr int kWide = 640, kHigh = 480;
    Rig r(o, kWide, kHigh);
    Engine& e = r.engine;
    ImpactParams p = angled(45);
    e.post([=](Engine& g) {
        g.setParams(p);
        g.setOverlays(0);
        g.pinch(1, 0, 0);  // a camera held by hand stays where it is
    });
    for (int i = 0; i < 2000 && r.step(); ++i) {}
    CHECK(!r.step());  // without spin there is nothing to draw
    p.impactorSpin = 9;
    e.post([=](Engine& g) { g.setParams(p); });
    r.frames(60);
    CHECK(r.step());
    const auto early = e.readPixels();
    r.frames(int(24.0 / 9 / 4 / 0.2 / r.frameTime));  // a quarter of a turn, at 0.2 hours per second
    CHECK(r.step());
    const auto before = e.readPixels();
    r.launch();
    const auto after = e.readPixels();
    CHECK(e.frameClock().hours < 0.05);
    // Theia in eight by eight parts. The single balls start where they were made, but each part keeps its brightness.
    const Staging planets = e.staging();
    float x = 0, y = 0, depth = 1;
    CHECK(e.camera().matrices().project(toFloat(planets.impactor.pos), x, y, depth));
    const float reach = 0.7f * float(planets.impactor.radius) / e.camera().matrices().pixelSize(depth);
    auto parts = [&](const std::vector<uint8_t>& px) {
        std::array<double, 64> sum{}, count{};
        for (int row = 0; row < kHigh; ++row)
            for (int column = 0; column < kWide; ++column) {
                const float u = (float(column) + 0.5f - x) / reach, v = (float(row) + 0.5f - y) / reach;
                if (std::abs(u) >= 1 || std::abs(v) >= 1) continue;
                const size_t part = size_t(4 + 4 * u) + 8 * size_t(4 + 4 * v), at = size_t(row * kWide + column) * 4;
                sum[part] += px[at] + px[at + 1] + px[at + 2];
                ++count[part];
            }
        for (size_t k = 0; k < 64; ++k) sum[k] /= std::max(count[k], 1.0);
        return sum;
    };
    auto apart = [&](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
        const auto left = parts(a), right = parts(b);
        std::array<double, 64> change;
        for (size_t k = 0; k < 64; ++k) change[k] = std::abs(left[k] - right[k]);
        std::sort(change.begin(), change.end());
        return change[32];  // of most parts: the arrows across the others are gone after the start
    };
    std::printf("    Theia, %.0f dots across: the start changes most parts by less than %.1f, a quarter of a turn by more than %.1f\n", 2 * reach / 0.7,
                apart(before, after), apart(early, before));
    CHECK_LT(apart(before, after), 0.5 * apart(early, before));

    // The marks belong to the run: a file brings them back, and a run that goes on from there keeps them.
    CHECK(r.runTo(0.2));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    const auto shown = seenFromAbove(r, 0.1);
    SavedRun run = throughFile(r);
    CHECK(run.turned[1] != 0);
    open(r, run);
    const double kept = meanDifference(shown, seenFromAbove(r, 0.1));
    CHECK(throughFile(r).turned[1] == run.turned[1]);
    run.turned[1] = 0;  // as if the angle had not been kept
    open(r, run);
    const double lost = meanDifference(shown, seenFromAbove(r, 0.1));
    std::printf("    reopened, a dot differs by %.3f on average, without the angle by %.3f\n", kept, lost);
    CHECK_LT(kept, 0.05);
    CHECK_LT(10 * kept, lost);
    r.done();
}

// A name on its way to another place is a movement like any other: the picture goes on until it is there.
TEST("engine/in a scene that stands still no name is left on its way to another place") {
    using enum BodyType;
    Rig r(1e6, 1 / 60.0);
    Engine& e = r.engine;
    ImpactParams p;
    p.bodies = {{Hole, 4.3e6f}, {Star, 6, 0.3f, {200, 0, 0}, {0, 53, 0}}, {Star, 3, 0.3f, {-60, 190, 0}, {-50, -16, 0}}, {Star, 10, 0.3f, {-100, -210, 0}, {42, -20, 0}}};
    e.post([=](Engine& g) { g.setParams(p); });
    r.launch();
    CHECK(r.runTo(1.5));
    e.post([](Engine& g) {
        g.pause();
        g.snap(CameraSnap::Manual);
    });
    const auto resting = [&] {
        for (int i = 0; i < 2000 && r.step(); ++i) {}
        return e.readPixels();
    };
    resting();
    int moments = 0, on = 0;
    size_t most = 0;
    for (double hours = 1.5; hours > 0; hours -= 0.05, ++moments) {
        e.post([=](Engine& g) { g.scrubTo(hours); });
        const auto first = resting();
        e.post([=](Engine& g) { g.scrubTo(hours); });
        const auto second = resting();
        size_t apart = 0;
        for (size_t i = 0; i < first.size(); ++i) apart += std::abs(int(first[i]) - int(second[i])) > 30;
        most = std::max(most, apart);
        on += apart > 30;
    }
    std::printf("    %d of %d pictures at rest change when they are drawn again, the worst in %zu numbers\n", on, moments, most);
    CHECK(moments == 30 && on == 0);
    r.done();
}

// Two scenes of six planets, in which the same names stand elsewhere.
namespace {
const std::vector<PlacedBody> kSix = {{BodyType::Planet, 1}, {BodyType::Planet, 0.7f, 0.3f, {3.2f, 0.1f, 0.4f}, {-0.6f, 0.1f, 0}},
                                      {BodyType::Planet, 0.5f, 0.3f, {-1.8f, 2.9f, -0.3f}, {0.3f, -0.5f, 0}}, {BodyType::Planet, 0.6f, 0.3f, {-2.9f, -2.2f, 0.2f}, {0.4f, 0.4f, 0}},
                                      {BodyType::Planet, 0.3f, 0.3f, {1.5f, -4.1f, -0.5f}, {-0.2f, 0.6f, 0}}, {BodyType::Planet, 0.4f, 0.3f, {4.9f, 2.6f, 0.1f}, {-0.5f, -0.2f, 0}}},
                              kOtherSix = {{BodyType::Planet, 1, 0.3f, {0, 6, 0}}, {BodyType::Planet, 0.7f, 0.3f, {0, -6, 1}}, {BodyType::Planet, 0.5f, 0.3f, {1, 0, 0}},
                                           {BodyType::Planet, 0.6f, 0.3f, {5, 1, 0}}, {BodyType::Planet, 0.3f, 0.3f, {-5, 1, 2}}, {BodyType::Planet, 0.4f, 0.3f, {-4, -4, 0}}};

ImpactParams withBodies(const std::vector<PlacedBody>& bodies) {
    ImpactParams p;
    p.particleCount = 4000;
    p.bodies = bodies;
    return p;
}

size_t numbersApart(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    CHECK(a.size() == b.size());
    size_t n = 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) n += std::abs(int(a[i]) - int(b[i])) > 30;
    return n;
}
}  // namespace

// Names stay where they are for as long as that is good enough. In a scene that is opened that must not mean: where those of the last one were.
TEST("engine/a scene that is opened looks the same whatever was there before") {
    const auto rest = [](Rig& r) {
        for (int i = 0; i < 3000 && r.step(); ++i) {}
        CHECK(!r.step());
    };
    const auto seen = [&](const std::vector<std::vector<PlacedBody>>& scenes) {
        Rig r(1e6, 1 / 60.0);
        for (const std::vector<PlacedBody>& bodies : scenes) {
            r.engine.post([p = withBodies(bodies)](Engine& g) {
                g.setParams(p);
                g.snap(CameraSnap::Auto);
            });
            rest(r);
        }
        const auto px = r.engine.readPixels();
        r.done();
        return px;
    };
    const auto alone = seen({kSix}), after = seen({kOtherSix, kSix});

    // Two saved runs, the second one opened while the first stands still at the very same hour, and by hand the camera stays where
    // it is: nothing seems to have moved then. Looked for once more the names are to be found where they are.
    const auto saved = [](const std::vector<PlacedBody>& bodies) {
        Rig r;
        r.engine.post([p = withBodies(bodies)](Engine& g) { g.setParams(p); });
        r.launch();
        CHECK(r.runTo(0.1));
        SavedRun run = throughFile(r);
        run.playhead = 0;
        r.done();
        return run;
    };
    const SavedRun first = saved(kSix), second = saved(kOtherSix);
    Rig r(1e6, 1 / 60.0);
    open(r, first);
    r.engine.post([](Engine& g) { g.setOverlays(OVERLAY_LABELS); });
    rest(r);
    r.engine.post([](Engine& g) { g.snap(CameraSnap::Manual); });
    rest(r);
    open(r, second);
    rest(r);
    const auto opened = r.engine.readPixels();
    r.engine.post([](Engine& g) { g.setOverlays(0); });
    rest(r);
    const auto bare = r.engine.readPixels();
    r.engine.post([](Engine& g) { g.setOverlays(OVERLAY_LABELS); });
    rest(r);
    const auto again = r.engine.readPixels();
    r.done();
    std::printf("    %zu and %zu of %zu numbers differ, %zu belong to names\n", numbersApart(alone, after), numbersApart(opened, again), alone.size(),
                numbersApart(bare, again));
    CHECK(numbersApart(alone, after) < alone.size() / 5000);
    CHECK(numbersApart(opened, again) < alone.size() / 5000);
    CHECK(numbersApart(bare, again) > alone.size() / 500);
}

// What the GPU saw of the ground comes back pictures later, when the viewer may be somewhere else.
TEST("engine/leaving the ground at once stays left, and coming back at once lands in the right place") {
    Rig r;
    Engine& e = r.engine;
    auto rest = [&] { for (int i = 0; i < 2000 && r.step(); ++i) {} };
    rest();
    for (int seen = 1; seen <= 3; ++seen) {
        for (CameraSnap to : {CameraSnap::Tilt, CameraSnap::Top, CameraSnap::Track}) {
            e.post([](Engine& g) { g.snap(CameraSnap::Ground); });
            r.frames(seen);
            CHECK(e.camera().grounded());
            e.post([to](Engine& g) { g.snap(to); });
            for (int i = 0; i < 6; ++i) {
                r.step();
                CHECK(!e.camera().grounded());
            }
            rest();
            CHECK(e.published().camera == to && !e.camera().grounded() && e.camera().flight() == 0);
        }
    }
    e.post([](Engine& g) { g.snap(CameraSnap::Ground); });
    rest();
    const Vec3d place = e.camera().ground().place();
    e.post([](Engine& g) { g.snap(CameraSnap::Tilt); });
    rest();
    e.post([](Engine& g) { g.snap(CameraSnap::Ground); });
    r.step();
    e.post([](Engine& g) { g.snap(CameraSnap::Tilt); g.snap(CameraSnap::Ground); });
    rest();
    CHECK(e.published().camera == CameraSnap::Ground && e.camera().flight() == 1);
    CHECK(length(e.camera().ground().place() - place) < 1e-3);
    r.done();
}

// The view from the ground has passes, inputs and a read-back of its own.
TEST("engine/standing on Earth shows Theia over the horizon, rides with the rock, and leaves nothing behind") {
    Rig r;
    Engine& e = r.engine;
    ImpactParams calm;  // planets that turn never show the same picture twice
    calm.particleCount = kParticles;
    e.post([calm](Engine& g) { g.setParams(calm); g.setOverlays(0); g.snap(CameraSnap::Tilt); });
    auto rested = [&] {
        for (int i = 0; i < 2000 && r.step(); ++i) {}
        return e.readPixels();
    };
    const std::vector<uint8_t> orbit = rested();
    ImpactParams p = calm;
    p.targetSpin = 8.0f;
    e.post([p](Engine& g) { g.setParams(p); g.snap(CameraSnap::Ground); });
    rested();
    CHECK(e.published().camera == CameraSnap::Ground);
    auto theia = [&](float& x, float& y) {
        const SceneBody* b = nullptr;
        for (const SceneBody& k : e.scene().bodies)
            if (k.kind == ClumpKind::Impactor) b = &k;
        float depth;
        return b && e.camera().matrices().project(b->pos, x, y, depth) && x > 0 && x < 320 && y > 0 && y < 200;
    };
    float x = 0, y = 0;
    CHECK(theia(x, y));
    // The GPU has found the ground: the outermost particles lie half a spacing below the surface.
    const double equator = e.staging().target.equator(), pole = equator * (1 - e.staging().target.flatness);
    std::printf("    ground at %.3f, Earth from %.3f to %.3f\n", e.camera().ground().height(), pole, equator);
    CHECK(e.camera().ground().height() > pole - 0.12 && e.camera().ground().height() < equator + 0.02);

    // It turns with Earth, at any pace and backward in the replay.
    const Vec3d start = e.camera().ground().place();
    auto turned = [&](const Vec3d& from) {
        const Vec3d q = e.camera().ground().place();
        return std::atan2(from.x * q.y - from.y * q.x, from.x * q.x + from.y * q.y);
    };
    r.launch();
    CHECK(r.runTo(0.3));
    e.post([](Engine& g) { g.pause(); });
    r.step();
    const double angle = turned(start), due = e.staging().target.spin * units::fromHours(e.frameClock().hours);
    std::printf("    turned by %.3f, Earth by %.3f\n", angle, due);
    // The GPU tells where the ground goes two or three pictures later, each of them a hundredth of an hour here.
    CHECK(angle < 1.02 * due && angle > 0.98 * due - 3.5 * e.staging().target.spin * units::fromHours(0.01));
    CHECK(theia(x, y));
    e.post([](Engine& g) { g.replay(-1); });
    CHECK(r.until([&] { return e.frameClock().hours < 0.02; }));
    std::printf("    %.3f away from the start after going back\n", turned(start));
    CHECK(std::abs(turned(start)) < 0.15 * due);

    // Every way to look at it, also in the middle of the impact.
    e.post([](Engine& g) { g.goLive(); g.resume(); });
    CHECK(r.runTo(1.0));
    for (uint32_t view = 0; view < 4; ++view)
        for (float soft : {0.0f, 0.5f, 1.0f})
            for (int look = 0; look < 4; ++look) {
                e.post([=](Engine& g) {
                    g.setViewMode(view);
                    g.setSoftness(soft);
                    g.setLiquidSkin(look & 1);
                    g.setCutOpen(look & 2);
                    g.setOverlays(63);
                });
                r.frames(3);
            }
    e.post([](Engine& g) { g.touchDown(100, 100); g.touchMove(140, 90); g.touchUp(300, 0); g.pinch(1.5f, 20, 10); });
    r.frames(5);
    CHECK(e.published().camera == CameraSnap::Ground);

    e.post([p](Engine& g) {
        g.setViewMode(0); g.setSoftness(0); g.setLiquidSkin(false); g.setCutOpen(false); g.setOverlays(0);
        g.reset();
        g.setParams(p);
    });
    rested();
    CHECK(theia(x, y));
    e.post([calm](Engine& g) { g.setParams(calm); g.snap(CameraSnap::Tilt); });
    CHECK(samePicture(rested(), orbit));
    r.done();
}

TEST("engine/from the ground there is land under a blue sky, whoever is under rock sees embers, and nothing stays behind") {
    Rig r;
    Engine& e = r.engine;
    ImpactParams p = angled(5);
    e.post([p](Engine& g) { g.setParams(p); g.setOverlays(0); g.setSoftness(0); g.setLiquidSkin(false); g.setSea(false); g.snap(CameraSnap::Ground); });
    auto shows = [&](bool worlds, bool sun) {
        e.post([=](Engine& g) { g.setWorlds(worlds); g.setSunlight(sun); });
        r.frames(120);  // the last thousandths of the eye's way move sharp mountains
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    struct Color { double red = 0, blue = 0; };
    auto rows = [](const std::vector<uint8_t>& px, int from, int to) {
        Color c;
        for (size_t i = size_t(from) * 320 * 4; i < size_t(to) * 320 * 4; i += 4) { c.red += px[i]; c.blue += px[i + 2]; }
        const double n = double(to - from) * 320;
        return Color{c.red / n, c.blue / n};
    };
    const auto balls = shows(false, true), day = shows(true, true), night = shows(true, false), again = shows(true, true);
    const Color sky = rows(day, 160, 190), land = rows(day, 230, 240), black = rows(night, 160, 190);
    std::printf("    red and blue over the horizon %.0f %.0f, without sunlight %.0f %.0f, of the land %.0f %.0f\n", sky.red, sky.blue, black.red, black.blue, land.red, land.blue);
    CHECK(sky.blue > 2 * sky.red && sky.blue > 30);
    CHECK(black.blue < 0.3 * sky.blue);
    CHECK(land.red > 40);
    CHECK(samePicture(day, again, 1));
    CHECK(!samePicture(day, balls, 1));

    // Theia comes down on it. Under her, or under what she throws up, there is glowing rock, not the hollow inside.
    e.post([](Engine& g) { g.setSpeed(4); });  // so fast that the eye does not get up in time
    r.launch();
    int buried = 0;
    double most = 0, least = 255;
    CHECK(r.until([&] {
        if (e.camera().ground().buried() > 0.02) {
            const Color c = rows(e.readPixels(), 0, 240);
            least = std::min(least, c.red);
            most = std::max(most, c.blue / std::max(c.red, 1.0));
            ++buried;
        }
        return e.frameClock().hours > 1.5;
    }));
    std::printf("    %d pictures from under rock, %.0f of red or more, at most %.2f times as blue\n", buried, least, most);
    CHECK(buried > 0 && least > 20);
    CHECK_LT(most, 0.6);
    r.done();
}

// A cycle of physics at 250,000 particles takes a phone several pictures, and whoever moves a slider looks at it meanwhile.
TEST("engine/changed planets are in the next picture, and the solver waits until nobody changes them") {
    Rig r;
    Engine& e = r.engine;
    auto rested = [&] {
        for (int i = 0; i < 2000 && r.step(); ++i) {}
        return e.readPixels();
    };
    rested();
    e.post([](Engine& g) {
        g.setOverlays(0);
        g.pinch(1, 0, 0);  // a camera held by hand stays at Earth and does not look for a better place
    });
    auto apart = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
        double sum = 0;
        for (size_t i = 0; i < a.size(); ++i) sum += std::abs(int(a[i]) - int(b[i]));
        return sum;
    };
    const auto before = rested();
    CHECK(e.published().telemetry.settling == 1.0);
    ImpactParams p = angled(45);
    for (int i = 1; i <= 12; ++i) {
        p.massRatio = 0.13f + 0.02f * float(i);
        p.coreFraction = 0.30f + 0.02f * float(i);
        e.post([p](Engine& g) { g.setParams(p); });
        r.step();
    }
    const auto next = e.readPixels();
    CHECK(e.published().telemetry.settling == 0.0);
    const auto after = rested();
    CHECK(e.published().telemetry.settling == 1.0);
    std::printf("    the next picture is %.1f %% of the way there\n", 100 * (1 - apart(next, after) / apart(before, after)));
    CHECK_LT(apart(next, after), 0.15 * apart(before, after));
    r.done();
}

TEST("engine/a picture at rest gets every pixel, a moving one as many as the GPU has time for") {
    Engine::Options o = Rig::options(1e6);
    o.renderScale = 0;
    Rig r(o, 1500, 1200);
    Engine& e = r.engine;
    ImpactParams p = angled(45);
    p.impactorSpin = 9;
    e.post([=](Engine& g) {
        g.setParams(p);
        g.setLiquidSkin(true);
        g.setSoftness(0.5f);
    });
    auto finer = [&] { return e.published().telemetry.renderScale; };
    CHECK(r.until([&] { return finer() > 0 && finer() < 1; }, 400));  // a computer without a GPU never has the time
    r.frames(40);
    CHECK(r.step() && finer() < 1);  // turning planets are never at rest

    p.impactorSpin = 0;
    e.post([=](Engine& g) { g.setParams(p); });
    auto rested = [&] {
        for (int i = 0; i < 400; ++i)
            if (!r.step()) return true;
        return false;
    };
    CHECK(rested() && finer() == 1);
    e.post([](Engine& g) { g.setViewMode(VIEW_MATERIAL); });  // another look at what rests
    r.frames(2);
    CHECK(finer() == 1);
    CHECK(rested() && finer() == 1);
    e.post([](Engine& g) { g.pinch(1.3f, 0, 0); });
    r.frames(3);
    CHECK(finer() < 1);
    CHECK(rested() && finer() == 1);
    r.done();
}

TEST("engine/a scene with stars gets softer while its pictures take too long, and is sharp at rest") {
    Engine::Options o = Rig::options(1e6);
    o.renderScale = 0;
    Rig r(o, 800, 600);
    r.frameTime = 0.1;
    Engine& e = r.engine;
    ImpactParams p;
    p.particleCount = 0;
    p.bodies = {{BodyType::Star, 1.0f}, {BodyType::Star, 0.5f, 0.3f, {6, 0, 0}, {}}};
    e.post([=](Engine& g) { g.setParams(p); });
    auto finer = [&] { return e.published().telemetry.renderScale; };
    r.launch();
    CHECK(r.until([&] { return finer() > 0 && finer() < 1; }, 60));  // a computer without a GPU never has the time
    r.frames(20);
    CHECK(finer() >= Governor::kScales[Governor::kSoft]);
    e.post([](Engine& g) { g.setFullSharpness(true); });
    r.frames(3);
    CHECK(finer() == 1);
    r.frames(20);
    CHECK(finer() == 1);
    e.post([](Engine& g) { g.setFullSharpness(false); });
    CHECK(r.until([&] { return finer() < 1; }, 60));
    e.post([](Engine& g) { g.pause(); });
    CHECK([&] { for (int i = 0; i < 100; ++i) if (!r.step()) return true; return false; }());
    CHECK(finer() == 1);
    r.done();
}

TEST("engine/the first picture stands still, with the panels where they are") {
    Rig r;
    r.engine.post([](Engine& e) { e.setInsets(60, 0, 0, 80); });
    r.step();
    const CameraMatrices first = r.engine.camera().matrices();
    r.frames(20);
    const CameraMatrices later = r.engine.camera().matrices();
    std::printf("    zoom %.3f, then %.3f; middle at %.3f %.3f, then %.3f %.3f\n", first.projScale, later.projScale, first.offsetX, first.offsetY,
                later.offsetX, later.offsetY);
    CHECK(first.projScale == later.projScale && first.offsetX == later.offsetX && first.offsetY == later.offsetY);
    r.done();
}

TEST("engine/fingers on the screen before there is a picture change nothing") {
    Rig a, b;
    b.engine.post([](Engine& e) {
        e.touchDown(20, 20);
        e.touchMove(300, 200);
        e.touchUp(4000, -3000);
        e.pinch(0.3f, 120, -80);
        e.touchDown(20, 20);
        e.touchMove(200, 100);
    });
    a.frames(20);
    b.frames(20);
    const CameraPose p = a.engine.camera().pose(), q = b.engine.camera().pose();
    std::printf("    camera %.3f R away, %.3f R beside where it belongs, turned by %.3f\n", q.distance, length(q.target - p.target), q.yaw - p.yaw);
    CHECK(q.distance == p.distance && length(q.target - p.target) == 0 && q.yaw == p.yaw && q.pitch == p.pitch);
    // The finger that is still down takes the camera along from where it is by then.
    b.engine.post([](Engine& e) { e.touchMove(210, 100); });
    b.frames(40);
    CHECK_NEAR(b.engine.camera().pose().yaw - p.yaw, -10 * 3.6 / 240, 1e-3);
    a.done();
    b.done();
}

TEST("engine/a camera steered by hand is moved by nothing but fingers") {
    Rig r;
    Engine& e = r.engine;
    struct Seen { Vec3d target; double distance, yaw, pitch; };
    auto earth = [&] { return toDouble(e.scene().earth().pos); };
    auto look = [&] {
        const CameraPose p = e.camera().pose();
        return Seen{p.target, p.distance, p.yaw, p.pitch};
    };
    auto same = [](const Seen& a, const Seen& b, double off) {
        std::printf("    %.4f R from where it was, %.4f and %.4f R away, turned by %.4f and %.4f\n", length(a.target - b.target), a.distance,
                    b.distance, b.yaw - a.yaw, b.pitch - a.pitch);
        return length(a.target - b.target) < off && std::abs(a.distance - b.distance) < 1e-3 && std::abs(a.yaw - b.yaw) < 1e-3 &&
               std::abs(a.pitch - b.pitch) < 1e-3;
    };
    auto turn = [](Engine& g) {
        g.touchDown(100, 100);
        g.touchMove(130, 90);
        g.touchUp(0, 0);
    };
    e.post([](Engine& g) { g.setParams(angled(45)); g.setSpeed(2); });
    r.launch();
    CHECK(e.published().camera == CameraSnap::Auto);
    e.post(turn);
    r.frames(60);
    CHECK(e.published().camera == CameraSnap::Manual);
    const Seen mine = look();
    // Through the impact and as the debris flies apart, which Auto would follow.
    for (int i = 0; i < 4000 && e.frameClock().hours < 2.5; ++i) r.frames(1);
    CHECK(e.frameClock().hours >= 2.5);
    e.post([](Engine& g) { g.pause(); });
    r.frames(60);
    CHECK(e.published().camera == CameraSnap::Manual && same(mine, look(), 0.02));
    // The next crash is looked at from there, too.
    e.post([](Engine& g) { g.reset(); });
    r.frames(60);
    CHECK(e.published().telemetry.mode == RunMode::Staged && e.published().camera == CameraSnap::Manual && same(mine, look(), 0.02));

    // Auto takes it back, and the button stops it on its way, right where it is.
    e.post([](Engine& g) { g.pinch(0.3f, 0, 0); });
    r.frames(60);
    e.post([](Engine& g) { g.snap(CameraSnap::Auto); });
    r.frames(4);
    const double under = e.camera().pose().distance;
    e.post([](Engine& g) { g.snap(CameraSnap::Manual); });
    r.frames(1);
    const Seen stopped = look();
    r.frames(60);
    CHECK(e.published().camera == CameraSnap::Manual && same(stopped, look(), 1e-3) && std::abs(under / stopped.distance - 1) < 0.2);

    // From a place where nothing of a new crash can be seen it does look for the planets, once, and still is in his hands.
    e.post([](Engine& g) { g.pinch(4, 0, 0); });
    r.frames(60);
    e.post([](Engine& g) { g.pinch(1, 4000, 0); });
    r.frames(60);
    CHECK(length(look().target - earth()) > 8);
    e.post([](Engine& g) { g.reset(); });
    r.frames(60);
    float x, y, depth;
    CHECK(e.published().camera == CameraSnap::Manual && e.camera().matrices().project(toFloat(earth()), x, y, depth) && x > 0 && y > 0);

    // Around a body one has picked, one finger turns the view, and the camera goes on following it.
    e.post([=](Engine& g) { g.track(2); });
    r.frames(60);
    CHECK(e.published().camera == CameraSnap::Track);
    e.post(turn);
    r.frames(60);
    CHECK(e.published().camera == CameraSnap::Track && e.published().trackedId == 2);
    e.post([](Engine& g) { g.track(0); });
    r.frames(2);
    const Seen left = look();
    r.frames(60);
    CHECK(e.published().camera == CameraSnap::Manual && same(left, look(), 1e-3));
    r.done();
}

TEST("engine/two big worlds that merge and part again pull at no camera") {
    // What counts as Earth jumps here: it is one body with Theia as soon as they touch, and two again as they part.
    Rig r;
    Engine& e = r.engine;
    ImpactParams p = angled(47);
    p.massRatio = 0.5;
    p.velocity = 0.99;
    e.post([=](Engine& g) { g.setParams(p); g.setSpeed(2); });
    r.frames(60);
    e.post([](Engine& g) { g.snap(CameraSnap::Manual); });
    r.launch();
    const CameraPose mine = e.camera().pose();
    double moved = 0, jump = 0;
    Vec3f earth = e.scene().earth().pos;
    auto watch = [&] {
        r.frames(1);
        const CameraPose now = e.camera().pose();
        moved = std::max({moved, length(now.target - mine.target), std::abs(now.distance - mine.distance), std::abs(now.yaw - mine.yaw), std::abs(now.pitch - mine.pitch)});
        jump = std::max(jump, double(length(e.scene().earth().pos - earth)));
        earth = e.scene().earth().pos;
    };
    for (int i = 0; i < 6000 && e.frameClock().hours < 2.5; ++i) watch();
    std::printf("    live to %.2f h: Earth jumped by %.3f R, the camera moved by %.4f\n", e.frameClock().hours, jump, moved);
    CHECK(e.frameClock().hours >= 2.5 && jump > 0.2 && moved < 1e-6);
    e.post([](Engine& g) { g.scrubTo(0.3); g.replay(2); });
    for (int i = 0; i < 2000 && e.frameClock().hours < 2.4; ++i) watch();
    std::printf("    replay: the camera moved by %.4f\n", moved);
    CHECK(moved < 1e-6 && e.published().camera == CameraSnap::Manual);

    // One that follows Earth on purpose glides there.
    e.post([](Engine& g) { g.scrubTo(0.3); g.snap(CameraSnap::Disk); });
    r.frames(400);
    e.post([](Engine& g) { g.replay(1); });
    double most = 0;
    Vec3d last = e.camera().pose().target;
    for (int i = 0; i < 3000 && e.frameClock().hours < 2.4; ++i) {
        r.frames(1);
        const Vec3d now = e.camera().pose().target;
        most = std::max(most, length(now - last));
        last = now;
    }
    std::printf("    following: at most %.4f R from picture to picture\n", most);
    CHECK(most < 0.15 * jump);
    r.done();
}

TEST("engine/a camera button pressed before there is a picture counts as soon as there is one") {
    for (const CameraSnap s : {CameraSnap::Impact, CameraSnap::Disk, CameraSnap::Edge}) {
        Rig early, late;
        early.engine.post([=](Engine& e) { e.snap(s); });
        early.frames(8);
        late.frames(8);
        late.engine.post([=](Engine& e) { e.snap(s); });
        late.frames(60);
        const CameraPose p = early.engine.camera().pose(), q = late.engine.camera().pose();
        std::printf("    button %d: %.3f R away and %.3f, %.4f R apart\n", int(s), p.distance, q.distance, length(p.target - q.target));
        CHECK_NEAR(p.distance, q.distance, 0.01);
        CHECK(length(p.target - q.target) < 0.01);
        CHECK_NEAR(p.yaw, q.yaw, 0.01);
        CHECK_NEAR(p.pitch, q.pitch, 0.01);
        CHECK(early.engine.published().camera == s);
        early.done();
        late.done();
    }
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

namespace {

// An engine with a window that can be taken away, as when the user leaves the app.
class WindowRig {
public:
    Engine engine;
    double now = 1;
    bool ok = false;

    explicit WindowRig(const Engine::Options& o) : engine(o) {
        ok = engine.init({VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME}, true);
        CHECK(ok);
        if (ok) come();
    }
    void come() {
        const auto create = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(
            vkGetInstanceProcAddr(engine.device().instance(), "vkCreateHeadlessSurfaceEXT"));
        const VkHeadlessSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
        VkSurfaceKHR s = VK_NULL_HANDLE;
        CHECK(create(engine.device().instance(), &ci, nullptr, &s) == VK_SUCCESS);
        engine.post([](Engine& e) { e.setBackground(false); });
        engine.attachSurface(s, 320, 240, 1.0f);
    }
    void leave() {
        engine.post([](Engine& e) { e.setBackground(true); });
        engine.detachSurface();
    }
    bool step() { return engine.frame(now += 0.02); }
    template <class Done> bool until(Done done, int limit = 60000) {
        for (int i = 0; i < limit; ++i) {
            if (done()) return true;
            step();
        }
        return false;
    }
    double hours() const { return units::hours(engine.recorder().endTime()); }
};

}  // namespace

// They look for them in the first picture a quarter of a second after the last movement. The window may give no image just then.
TEST("engine/names of a scene find their best places although the window has nothing to draw into at that moment") {
    const auto seen = [](bool gone) {
        WindowRig r(Rig::options(1e6));
        const auto rest = [&] {
            for (int i = 0; i < 3000 && r.step(); ++i) {}
        };
        r.engine.post([p = withBodies(kSix)](Engine& g) { g.setParams(p); });
        for (int i = 0; i < 10; ++i) r.step();
        rest();
        for (int stroke = 0; stroke < 5; ++stroke) {
            for (int i = 0; i < 12; ++i) {
                r.engine.post([](Engine& g) {
                    g.touchDown(150, 120);
                    g.touchMove(162, 120);
                    g.touchUp(0, 0);
                });
                r.step();
            }
            CHECK(r.until([&] { return r.engine.camera().settled(); }));
            if (gone) {
                r.engine.resize(0, 0, 1.0f);
                for (int i = 0; i < 30; ++i) r.step();
                r.engine.resize(320, 240, 1.0f);
            }
            rest();
        }
        r.engine.detachSurface();
        r.engine.attachOffscreen(320, 240, 1.0f);
        rest();
        CHECK(r.engine.device().validationErrors() == 0);
        return r.engine.readPixels();
    };
    const auto there = seen(false), gone = seen(true);
    std::printf("    %zu of %zu numbers differ\n", numbersApart(there, gone), there.size());
    CHECK(numbersApart(there, gone) < there.size() / 5000);
}

// Not every driver shows a picture at the refresh that it is meant for. This one does not.
TEST("engine/where a window takes no time for its pictures, what they show goes by the app's clock") {
    WindowRig r(Rig::options(1e6));
    if (!r.ok) return;
    Engine& e = r.engine;
    CHECK(!e.device().canTimePictures());
    e.post([](Engine& g) { g.start(); });
    CHECK(r.until([&] { return r.hours() >= 0.4; }));
    e.post([](Engine& g) { g.pause(); });
    e.post([](Engine& g) { g.scrubTo(0.05); });
    e.post([](Engine& g) { g.replay(0.2f); });
    double last = 0, step = 0;
    for (int i = 0; i < 40; ++i) {
        const double first = (r.now += 1.0 / 60) + (i % 8 ? 0.03 : 0.08);  // the refreshes on offer are later now and then
        std::vector<Refresh> offers;
        for (int k = 0; k < 7; ++k) offers.push_back({first + k / 60.0, first + k / 60.0 - 0.01});
        e.frame(r.now, offers);
        CHECK(e.skip() == 0);
        const double shown = e.frameClock().hours;
        if (i == 5) step = shown - last;
        if (i > 5) CHECK_NEAR(shown - last, step, 1e-6);
        last = shown;
    }
    CHECK(step > 0);
    CHECK(e.device().validationErrors() == 0);
}

TEST("engine/a run goes on bit for bit without a window, and the picture is there again at once") {
    Rig seen;
    seen.launch();
    CHECK(seen.runTo(0.85));
    seen.engine.waitForAnalysis();

    Engine::Options o = Rig::options(0);  // the app's own portions
    o.renderScale = 0;
    WindowRig r(o);
    if (!r.ok) return;
    Engine& e = r.engine;
    e.post([](Engine& g) { g.start(); });
    r.step();
    r.leave();  // while the bodies still settle
    CHECK(r.until([&] { return r.hours() >= 0.3; }));
    CHECK(e.mode() == RunMode::Running && e.rest() == 0);
    e.setSpeed(0.05f);  // the pace is for watching
    r.come();
    // From where the run is, not from the last recorded moment: how far it is past that depends on
    // how much a computer gets done in one portion.
    const double back = e.frameClock().hours;
    CHECK(back > r.hours() - 0.03);
    r.step();
    CHECK_NEAR(e.frameClock().hours, back, 0.03);
    double last = e.frameClock().hours;
    for (int i = 0; i < 25; ++i) {  // half a second of watching at a twentieth of normal pace
        r.step();
        CHECK(e.frameClock().hours >= last);
        last = e.frameClock().hours;
    }
    CHECK_LT(last - back, 0.03);
    r.leave();
    CHECK(r.until([&] { return r.hours() >= 0.85; }));
    e.waitForAnalysis();
    checkSameRecording(seen.engine.recorder(), e.recorder(), 25);
    CHECK(e.bookmarks().size() == 1);

    // Without permission to go on, a run without a window stands still.
    e.post([](Engine& g) { g.setBackground(false); });
    CHECK(!r.step());
    const double still = r.hours();
    for (int i = 0; i < 20; ++i) CHECK(!r.step());
    CHECK(r.hours() == still && e.mode() == RunMode::Running);
    seen.done();
    CHECK(e.device().validationErrors() == 0);
}

TEST("engine/a run in the background respects heat, waits when told and pauses only where the user wants to be asked") {
    Engine::Options o = Rig::options(1e-3);  // one slice of work at a time, however fast this computer is
    o.renderScale = 0;
    WindowRig r(o);
    if (!r.ok) return;
    Engine& e = r.engine;
    e.post([](Engine& g) { g.start(); });
    r.step();
    r.leave();
    CHECK(r.step() && e.published().telemetry.launchPending);
    e.post([](Engine& g) { g.pause(); });  // Stop, before the run has even begun
    for (int i = 0; i < 20; ++i) CHECK(!r.step());
    CHECK(e.mode() == RunMode::Staged && !e.published().telemetry.launchPending);
    r.come();
    e.post([](Engine& g) { g.start(); });
    CHECK(r.until([&] { return e.mode() == RunMode::Running; }));
    r.leave();
    CHECK(r.until([&] { return r.hours() > 0.03; }));

    e.post([](Engine& g) { g.setThermal(kThermalSevere); });
    for (int i = 0; i < 60; ++i) r.step();
    CHECK(e.rest() > 0);
    e.post([](Engine& g) { g.setThermal(kThermalEmergency); });
    CHECK(r.step());  // asks to be looked at again
    CHECK(e.rest() >= 1);
    for (int i = 0; i < 5; ++i) r.step();
    const double held = r.hours();
    for (int i = 0; i < 20; ++i) r.step();
    CHECK(r.hours() == held && e.mode() == RunMode::Running);
    e.post([](Engine& g) { g.setThermal(kThermalNone); });

    // Without a share of the GPU, as with a low battery, it waits just as it is.
    CHECK(r.until([&] { return r.hours() > held + 0.05; }));
    e.post([](Engine& g) { g.setShare(0); });
    r.step();
    const double waits = r.hours();
    for (int i = 0; i < 20; ++i) CHECK(!r.step());
    CHECK(r.hours() == waits && e.mode() == RunMode::Running);
    e.post([](Engine& g) { g.setShare(1); });
    CHECK(r.until([&] { return r.hours() > waits + 0.05; }));

    // It pauses at the hour the user has chosen, and not before the clock says so.
    e.post([](Engine& g) { g.setBackground(true, 0.4); });
    CHECK(r.until([&] { return e.mode() == RunMode::Paused; }));
    CHECK(r.hours() >= 0.4 && r.hours() < 0.5);
    // Told to go on, it goes past that hour, up to the next one.
    e.post([](Engine& g) { g.setBackground(true, 0.4); g.resume(); });
    CHECK(r.step() && e.mode() == RunMode::Running);
    CHECK(r.until([&] { return e.mode() == RunMode::Paused; }));
    CHECK(r.hours() >= 0.8 && r.hours() < 0.9);

    // Without such an hour nothing but the user ends it.
    e.post([](Engine& g) { g.setBackground(true); g.resume(); });
    CHECK(r.until([&] { return r.hours() > 1.25; }));
    CHECK(e.mode() == RunMode::Running);
    e.post([](Engine& g) { g.pause(); });
    CHECK(!r.step());
    CHECK(e.mode() == RunMode::Paused);
    const double stopped = r.hours();
    CHECK(!r.step());
    CHECK(r.hours() == stopped);
    CHECK(e.device().validationErrors() == 0);
}

TEST("engine/a start that still waits is off as soon as the crash changes") {
    Rig r;
    Engine& e = r.engine;
    e.post([](Engine& g) { g.start(); });
    r.frames(1);
    CHECK(e.published().telemetry.launchPending && e.mode() == RunMode::Staged);
    e.post([](Engine& g) { g.setParams(angled(30)); });
    for (int i = 0; i < 5000 && e.published().telemetry.settling < 1; ++i) r.step();
    r.frames(50);
    CHECK(e.mode() == RunMode::Staged && !e.published().telemetry.launchPending);
    e.post([](Engine& g) { g.start(); });
    for (int i = 0; i < 200 && e.mode() == RunMode::Staged; ++i) r.step();
    CHECK(e.mode() == RunMode::Running);
    r.done();
}

TEST("engine/loose rocks tumble on without a jump, stand still with the crash and turn back with it") {
    Rig r;
    Engine& e = r.engine;
    e.post([](Engine& g) { g.start(); });
    for (int i = 0; i < 200 && e.mode() == RunMode::Staged; ++i) r.step();
    // Every rock makes whole turns while this goes from 0 to 1, the fastest one 47.
    auto turned = [&, last = e.tumble()]() mutable {
        const double now = e.tumble(), by = now - last;
        last = now;
        return by - std::round(by);
    };
    double all = 0;
    for (int i = 0; i < 300; ++i) {
        r.step();
        const double by = turned();
        CHECK(by >= 0 && 47 * by <= 0.61 * r.frameTime);
        all += by;
    }
    std::printf("    the fastest turned %.2f times until %.2f h\n", 47 * all, e.frameClock().hours);
    CHECK(all > 0);
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    turned();
    r.frames(20);
    CHECK(turned() == 0);
    e.post([](Engine& g) { g.scrubTo(g.frameClock().hours - 0.02); });
    double back = 0;
    for (int i = 0; i < 20; ++i) {
        r.step();
        const double by = turned();
        CHECK(47 * std::abs(by) <= 0.61 * r.frameTime);
        back += by;
    }
    CHECK(back < 0);
    r.done();
}

TEST("engine/one run after another out of sight, with part of the GPU") {
    WindowRig r(Rig::options(1e-3));
    if (!r.ok) return;
    Engine& e = r.engine;
    e.post([](Engine& g) { g.setShare(0.7f); });
    e.post([](Engine& g) { g.start(); });
    r.step();
    r.leave();
    for (float angle : {30.0f, 60.0f}) {  // what the app's night lab sends, with nothing to draw into all along
        e.post([](Engine& g) { g.reset(); });
        CHECK(!r.step());
        CHECK(e.published().telemetry.mode == RunMode::Staged && !e.published().telemetry.launchPending);
        ImpactParams p = e.published().params;
        p.angleDeg = angle;
        e.post([p](Engine& g) { g.setParams(p); });
        e.post([](Engine& g) { g.start(); });
        CHECK(r.until([&] { return e.mode() == RunMode::Running; }));
        double least = 1e9;
        CHECK(r.until([&] {
            if (r.hours() > 0.02) least = std::min(least, e.rest());
            return r.hours() > 0.05;
        }));
        CHECK(least > 0);
        CHECK(r.hours() < 1 && e.published().params.angleDeg == angle);
    }
    e.post([](Engine& g) { g.setShare(1); });
    CHECK(r.step() && e.rest() == 0);
    CHECK(e.device().validationErrors() == 0);
}

TEST("engine/without power everything stays where it is, on screen and out of sight, and goes on once from there") {
    WindowRig r(Rig::options(1e-3));
    if (!r.ok) return;
    Engine& e = r.engine;
    auto stays = [&] {
        for (int i = 0; i < 40 && r.step(); ++i) {}  // the last picture
        const Telemetry was = e.published().telemetry;
        CHECK(!r.step() && !r.step());
        const Telemetry is = e.published().telemetry;
        CHECK(is.settling == was.settling && is.hours == was.hours && is.mode == was.mode);
        return was;
    };
    for (bool seen : {true, false}) {
        e.post([](Engine& g) { g.setShare(0.7f); g.reset(); });
        r.step();
        ImpactParams p = e.published().params;
        p.angleDeg = seen ? 20.0f : 50.0f;
        e.post([p](Engine& g) { g.setParams(p); g.start(); });
        if (!seen) r.leave();
        CHECK(r.until([&] { const Telemetry t = e.published().telemetry; return t.launchPending && t.settling > 0.1 && t.settling < 0.8; }));  // the planets are settling
        e.post([](Engine& g) { g.setShare(0); });
        const Telemetry was = stays();
        CHECK(was.launchPending && was.mode == RunMode::Staged && was.settling > 0 && was.settling < 1);
        r.leave();  // the same when the app is left or comes back meanwhile
        stays();
        r.come();
        CHECK(stays().settling == was.settling);
        if (!seen) r.leave();

        e.post([](Engine& g) { g.setShare(0.7f); });
        CHECK(r.until([&] { return r.hours() > 0.03; }));
        CHECK(e.mode() == RunMode::Running && e.published().params.angleDeg == p.angleDeg);
        e.post([](Engine& g) { g.setShare(0); });
        CHECK(stays().mode == RunMode::Running);
        const double held = r.hours();
        e.post([](Engine& g) { g.setShare(1); });
        CHECK(r.until([&] { return r.hours() > held + 0.02; }));
        if (!seen) r.come();
    }
    CHECK(e.device().validationErrors() == 0);
}

TEST("engine/liquid skin and cut open change the picture, in every view and softness, and nothing stays behind") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.0));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    e.post([](Engine& g) {
        g.scrubTo(0.95);
        g.setOverlays(0);
        g.setShockInside(false);
    });
    r.arrive();
    auto shows = [&](bool liquid, bool cut) {
        e.post([=](Engine& g) {
            g.setLiquidSkin(liquid);
            g.setCutOpen(cut);
        });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    auto covered = [](const std::vector<uint8_t>& px) {
        size_t n = 0;
        for (size_t i = 0; i < px.size(); i += 4) n += px[i] + px[i + 1] + px[i + 2] > 30;
        return double(n);
    };
    auto closes = [](double more) { return more >= 0.99 && more < 1.25; };
    for (uint32_t view : {VIEW_THERMAL, VIEW_VELOCITY, VIEW_MATERIAL, VIEW_PHASE})
        for (float softness : {0.0f, 0.5f, 1.0f}) {
            e.post([=](Engine& g) {
                g.setViewMode(view);
                g.setSoftness(softness);
            });
            const auto plain = shows(false, false), liquid = shows(true, false), cut = shows(false, true), both = shows(true, true);
            CHECK(backAgain(plain, [&] { return shows(false, false); }));
            // Only what is torn is made of balls that a skin can close. Where nothing but glow is left, there are none.
            const size_t closed = dotsApart(liquid, plain, 0), inCut = dotsApart(both, cut, 0);
            std::printf("    view %u, fuzziness %.1f: the skin changes %zu dots, of a cut %zu\n", view, softness, closed, inCut);
            CHECK(softness == 1.0f ? samePicture(liquid, plain) : closed > plain.size() / 4 / 200);
            CHECK(softness == 1.0f ? samePicture(both, cut) : inCut > plain.size() / 4 / 50);
            // The skin closes the gaps between the balls and stays where they are.
            CHECK(closes(covered(liquid) / covered(plain)));
            CHECK(covered(cut) < covered(plain));
            CHECK(covered(cut) > 0.3 * covered(plain));
            CHECK(closes(covered(both) / covered(cut)));
        }
    r.done();
}

TEST("engine/real planets and sunlight change the picture each by itself, before and in a hit, and nothing stays behind") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.0));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    e.post([](Engine& g) { g.setOverlays(0); });
    auto shows = [&](bool worlds, bool sun) {
        e.post([=](Engine& g) {
            g.setWorlds(worlds);
            g.setSunlight(sun);
        });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    auto covered = [](const std::vector<uint8_t>& px) {
        size_t n = 0;
        for (size_t i = 0; i < px.size(); i += 4) n += px[i] + px[i + 1] + px[i + 2] > 12;
        return double(n);
    };
    // The camera's last thousandths of the way turn wide soft glow by one step of brightness.
    auto same = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
        size_t different = 0;
        for (size_t i = 0; i < a.size(); ++i) different += std::abs(int(a[i]) - int(b[i])) > 2;
        return a.size() == b.size() && different < a.size() / 400;
    };
    for (double hour : {0.3, 0.95}) {
        e.post([=](Engine& g) { g.scrubTo(hour); });
        r.frames(400);  // the last thousandths of the camera's way there
        for (uint32_t view : {VIEW_THERMAL, VIEW_MATERIAL})
            for (int look = 0; look < 4; ++look) {
                // Colors of material are painted onto real planets as onto a film. So glow differs there too, and thin cloud fades.
                const bool film = view == VIEW_THERMAL;
                e.post([=](Engine& g) {
                    g.setViewMode(view);
                    g.setVapor(film);
                    g.setLiquidSkin(look == 1);
                    g.setCutOpen(look == 2);
                    g.setSoftness(look == 3 ? 1.0f : 0.0f);
                });
                if (look == 3 && film) {  // the vapor cloud ends at what lies in it, seen or not
                    const double off = meanDifference(shows(true, false), shows(false, false));
                    std::printf("    %.2f h, view %u: %.3f of 255 between planets and balls at full softness, with the vapor\n", hour, view, off);
                    CHECK(off < 1);
                }
                e.post([=](Engine& g) { g.setVapor(film && look != 3); });
                const auto balls = shows(false, false), real = shows(true, false), lit = shows(true, true), dayBalls = shows(false, true);
                CHECK(same(shows(false, false), balls));
                CHECK(same(shows(true, true), lit));
                CHECK(same(real, balls) == (look == 3 && film));  // only glow: nothing solid is left to draw
                CHECK(!same(lit, real));
                CHECK(!same(dayBalls, balls));
                // The crust lies where the balls are, without holes. Balls made liquid reach past the surface.
                const double more = covered(real) / covered(balls);
                std::printf("    %.2f h, view %u, look %d: %.3f times what the balls cover\n", hour, view, look, more);
                CHECK((look == 3 && !film) || (more > (look == 1 ? 0.75 : 0.9) && more < 1.2));
            }
    }
    const Renderer::Surfaces& made = e.surfaces();
    std::printf("    %u of %u places of the surfaces looked at, %u wrong, %u empty\n", made.looked, made.places, made.wrong, made.empty);
    CHECK(made.places > 1000 && made.looked == made.places && made.wrong == 0 && made.empty == 0);
    r.done();
}

// What the Look page offers has to show, whatever the colors are: a switch without an effect is a broken one to whoever taps it.
TEST("engine/every switch and each step of fuzziness shows in all four color views of a crash") {
    struct Look {
        uint32_t overlays = OVERLAY_GRID | OVERLAY_ROCHE | OVERLAY_ESCAPE | OVERLAY_LABELS | OVERLAY_TRAILS | OVERLAY_SHOCKS;
        float softness = 0.42f;
        bool worlds = true, sun = true, skin = true, cut = false, inside = true, rain = true, vapor = true, sea = true;
    };
    struct Switch {
        const char* name;
        void (*flip)(Look&);
    };
    const Switch switches[] = {{"Real planets", [](Look& l) { l.worlds = false; }}, {"Sunlight", [](Look& l) { l.sun = false; }},
                               {"Liquid skin", [](Look& l) { l.skin = false; }}, {"Cut open", [](Look& l) { l.cut = true; }},
                               {"Shock inside", [](Look& l) { l.inside = false; }}, {"Vapor cloud", [](Look& l) { l.vapor = false; }},
                               {"Magma ocean", [](Look& l) { l.sea = false; }}, {"Grid", [](Look& l) { l.overlays ^= OVERLAY_GRID; }},
                               {"Roche limit", [](Look& l) { l.overlays ^= OVERLAY_ROCHE; }}, {"Escape speed", [](Look& l) { l.overlays ^= OVERLAY_ESCAPE; }},
                               {"Labels", [](Look& l) { l.overlays ^= OVERLAY_LABELS; }}, {"Trails", [](Look& l) { l.overlays ^= OVERLAY_TRAILS; }},
                               {"Shock waves", [](Look& l) { l.overlays ^= OVERLAY_SHOCKS; }}};
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.7));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    auto shows = [&](const Look& l) {
        e.post([=](Engine& g) {
            g.setOverlays(l.overlays);
            g.setSoftness(l.softness);
            g.setWorlds(l.worlds);
            g.setSunlight(l.sun);
            g.setLiquidSkin(l.skin);
            g.setCutOpen(l.cut);
            g.setShockInside(l.inside);
            g.setDebrisRain(l.rain);
            g.setVapor(l.vapor);
            g.setSea(l.sea);
        });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    const auto shown = [&](const char* name, const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
        const size_t n = dotsApart(a, b, 8);
        std::printf("  %s %zu%s", name, n, n > 12 ? "," : " IS TOO LITTLE,");
        CHECK(n > 12);
    };
    e.post([](Engine& g) { g.scrubTo(0.95); });
    r.arrive();
    for (uint32_t view : {VIEW_THERMAL, VIEW_VELOCITY, VIEW_MATERIAL, VIEW_PHASE}) {
        e.post([=](Engine& g) { g.setViewMode(view); });
        std::printf("    view %u, dots changed:", view);
        const auto all = shows({});
        for (const Switch& s : switches) {
            Look l;
            s.flip(l);
            shown(s.name, all, shows(l));
        }
        std::vector<uint8_t> before;
        for (float softness : {0.0f, 0.2f, 0.42f, 0.6f, 0.8f, 1.0f}) {
            Look l;
            l.softness = softness;
            auto px = shows(l);
            if (!before.empty()) shown("Fuzziness", before, px);
            before = std::move(px);
        }
        std::printf("\n");
    }
    // Rock takes a while to come back down.
    e.post([](Engine& g) { g.scrubTo(1.6); });
    r.frames(400);
    std::printf("    later:");
    Look dry;
    dry.rain = false;
    shown("Debris rain", shows({}), shows(dry));
    std::printf("\n");
    r.done();
}

// In Material and Phase colors planets are the same rock under the same light as in Thermal, only of another color.
TEST("engine/real planets are as real in material and phase colors as in thermal, before and in a hit") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.0));
    e.post([](Engine& g) {
        g.pause();
        g.setOverlays(0);
        g.setSoftness(0.42f);
    });
    r.frames(3);
    e.waitForAnalysis();
    auto light = [&](uint32_t view) {  // of each dot, with next to none for empty space
        e.post([=](Engine& g) { g.setViewMode(view); });
        for (int i = 0; i < 2000 && r.step(); ++i) {}
        const auto px = e.readPixels();
        std::vector<double> l(px.size() / 4);
        for (size_t i = 0; i < l.size(); ++i) l[i] = 0.2126 * px[4 * i] + 0.7152 * px[4 * i + 1] + 0.0722 * px[4 * i + 2];
        return l;
    };
    auto alike = [](const std::vector<double>& a, const std::vector<double>& b) {  // correlation where there is matter
        double n = 0, sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i] > 4 || b[i] > 4) ++n, sa += a[i], sb += b[i], saa += a[i] * a[i], sbb += b[i] * b[i], sab += a[i] * b[i];
        return (n * sab - sa * sb) / std::sqrt((n * saa - sa * sa) * (n * sbb - sb * sb));
    };
    for (double hour : {0.1, 0.95}) {
        e.post([=](Engine& g) {
            g.snap(CameraSnap::Auto);
            g.scrubTo(hour);
        });
        r.arrive();
        const auto thermal = light(VIEW_THERMAL);
        for (uint32_t view : {VIEW_MATERIAL, VIEW_PHASE, VIEW_VELOCITY}) {
            const double same = alike(thermal, light(view));
            std::printf("    %.2f h, view %u: light and shadow are %.2f as in Thermal\n", hour, view, same);
            if (view != VIEW_VELOCITY) CHECK(same > 0.93);
        }
    }
    r.done();
}

TEST("engine/the crust of Theia cracks open where the tides stretch it, not before, and that of a small world never") {
    // Glowing dots of Theia, close up on its night side as well.
    auto glows = [](Rig& r, double hour) {
        Engine& e = r.engine;
        e.post([=](Engine& g) { g.scrubTo(hour); });
        r.frames(30);
        e.waitForAnalysis();
        r.frames(3);
        const auto bodies = e.published().bodies;
        CHECK(bodies.size() == 2);
        if (bodies.size() != 2) return 0.0;
        const uint32_t theia = bodies[1].id;
        e.post([=](Engine& g) { g.track(theia); });
        r.frames(100);
        e.post([](Engine& g) { g.pinch(1.8f, 0, 0); });
        r.frames(200);
        const auto px = e.readPixels();
        size_t n = 0;
        for (size_t i = 0; i < px.size(); i += 4) n += px[i] > 150 && px[i + 1] > 0.3 * px[i] && px[i + 1] < 0.8 * px[i] && px[i + 2] < 0.35 * px[i];
        return double(n);
    };
    for (bool small : {false, true}) {
        Engine::Options o = Rig::options(1e6);
        o.renderScale = 1;
        o.autoParticles = 20000;
        Rig r(o, 640, 480);
        Engine& e = r.engine;
        ImpactParams p = angled(45);
        if (small) p.totalMass = kSmallMass;
        e.post([=](Engine& g) { g.setParams(p); });
        e.post([](Engine& g) { g.setOverlays(0); });
        r.launch();
        CHECK(r.runTo(small ? 0.7 : 0.6));
        e.post([](Engine& g) { g.pause(); });
        r.frames(3);
        const double before = glows(r, 0.05), near = glows(r, small ? 0.7 : 0.6);
        std::printf("    %s: %.0f dots of it glow at first, %.0f close to the hit\n", small ? "small" : "usual", before, near);
        CHECK(small ? near < 1.3 * before + 20 : near > 3 * before + 100);
        r.done();
    }
}

// Loose pieces are what liquid skin closes. So what it changes is what has come off the crust.
TEST("engine/a planet that a black hole draws out keeps a closed crust and is no heap of sand") {
    Engine::Options o = Rig::options(1e6);
    o.renderScale = 1;
    o.autoParticles = 12000;
    Rig r(o, 320, 240);
    Engine& e = r.engine;
    ImpactParams p;
    p.particleCount = 0;
    p.bodies = {{BodyType::Hole, 9.55e-4f, 0.3f, {}, {}}, {BodyType::Planet, 1, 0.3f, {14.1f, 0, 0}, {-5.825f, 3.363f, 0}}};
    e.post([=](Engine& g) {
        g.setParams(p);
        g.setOverlays(0);
        g.setSoftness(0.42f);
    });
    r.launch();
    CHECK(r.runTo(0.62));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    auto shows = [&](bool skin) {
        e.post([=](Engine& g) { g.setLiquidSkin(skin); });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    for (double hour : {0.36, 0.6}) {
        e.post([=](Engine& g) { g.scrubTo(hour); });
        r.frames(20);
        e.waitForAnalysis();
        r.frames(3);
        const SceneBody* planet = nullptr;
        for (const SceneBody& b : e.scene().bodies)
            if (b.kind == ClumpKind::Planet) planet = &b;
        CHECK(planet);
        if (!planet) return;
        const uint32_t id = planet->id;
        e.post([=](Engine& g) { g.track(id); });
        r.frames(100);
        e.post([](Engine& g) { g.pinch(2.0f, 0, 0); });
        r.frames(200);
        const auto bare = shows(false), closed = shows(true);
        size_t covered = 0;
        for (size_t i = 0; i < bare.size(); i += 4) covered += bare[i] + bare[i + 1] + bare[i + 2] > 30;
        const double loose = double(dotsApart(bare, closed, 8)) / double(std::max<size_t>(covered, 1));
        std::printf("    %.2f h: of %zu dots %.1f %% are loose pieces\n", hour, covered, 100 * loose);
        CHECK(covered > bare.size() / 4 / 20);
        CHECK(loose < 0.25);
    }
    r.done();
}

TEST("engine/a whole crust stays as it is with liquid skin on, and a little fuzziness does not blur it") {
    Rig r;
    Engine& e = r.engine;
    e.post([](Engine& g) { g.setOverlays(0); });
    auto shows = [&](bool liquid, float softness) {
        e.post([=](Engine& g) {
            g.setLiquidSkin(liquid);
            g.setSoftness(softness);
        });
        r.frames(100);
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    // How much neighboring dots differ: craters and cracks, not wide glow.
    auto detail = [](const std::vector<uint8_t>& px) {
        double sum = 0;
        for (size_t i = 4; i < px.size(); i += 4) sum += std::abs(int(px[i]) - int(px[i - 4]));
        return sum;
    };
    r.frames(400);  // the last thousandths of the camera's way there
    for (uint32_t view : {VIEW_THERMAL, VIEW_MATERIAL}) {
        e.post([=](Engine& g) { g.setViewMode(view); });
        const auto plain = shows(false, 0), liquid = shows(true, 0), shining = shows(true, 0.2f), fuzzy = shows(true, 0.26f);
        const double closed = meanDifference(plain, liquid), blur = detail(fuzzy) / detail(shining);
        std::printf("    view %u: %.3f of 255 between with and without liquid skin, %.3f of the detail left with fuzziness\n", view, closed, blur);
        CHECK_LT(closed, 0.2);
        CHECK(blur > 0.95);
        // What a cut lays bare is no crust: it dissolves as it does without a crust.
        e.post([](Engine& g) { g.setCutOpen(true); });
        const auto face = shows(false, 0.4f), melting = shows(false, 0.8f);
        e.post([](Engine& g) { g.setWorlds(false); });
        const auto balls = shows(false, 0.4f), meltingBalls = shows(false, 0.8f);
        e.post([](Engine& g) {
            g.setWorlds(true);
            g.setCutOpen(false);
        });
        const double change = meanDifference(face, melting), changeBalls = meanDifference(balls, meltingBalls);
        std::printf("    cut open: fuzziness changes it by %.3f, balls by %.3f\n", change, changeBalls);
        CHECK(change > 0.5 * changeBalls);
    }
    r.done();
}

TEST("engine/fuzziness takes the balls out of the picture without a jump at its end") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.0));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    e.post([](Engine& g) {
        g.scrubTo(0.95);
        g.setOverlays(0);
    });
    r.frames(400);  // the last thousandths of the camera's way there
    auto shows = [&](float softness) {
        e.post([=](Engine& g) { g.setSoftness(softness); });
        r.frames(100);
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    const auto before = shows(0.95f), near = shows(0.99f), end = shows(1.0f);
    const double last = meanDifference(near, end), earlier = meanDifference(before, near);
    std::printf("    from 0.95 to 0.99 it changes by %.3f of 255, from there to 1 by %.3f\n", earlier, last);
    CHECK(earlier < 0.5 && last < 0.5);  // of 255: with the air painted as deep as the glow's middle it was 0.85
    r.done();
}

TEST("engine/what a hit throws out gets softer and softer from the left end of fuzziness to the right one") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.0));
    e.post([](Engine& g) {
        g.pause();
        g.setOverlays(0);
        g.setSunlight(false);  // one light for all of them
    });
    r.frames(400);
    for (const bool cloud : {true, false}) {
        double last = 1e9, first = 0;
        for (const float softness : {0.2f, 0.4f, 0.6f, 0.8f, 1.0f}) {
            e.post([=](Engine& g) {
                g.setVapor(cloud);
                g.setSoftness(softness);
            });
            r.frames(100);
            for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
            const auto p = e.readPixels();
            const int w = 320, h = int(p.size() / 4) / w;
            auto light = [&](int x, int y) { const uint8_t* c = &p[size_t(y * w + x) * 4]; return 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]; };
            double detail = 0;  // how far each dot stands out from its neighbors
            for (int y = 1; y < h - 1; ++y)
                for (int x = 1; x < w - 1; ++x) detail += std::abs(4 * light(x, y) - light(x - 1, y) - light(x + 1, y) - light(x, y - 1) - light(x, y + 1));
            detail /= double(w) * h;
            std::printf("    %s, fuzziness %.1f: detail %.2f\n", cloud ? "cloud" : "no cloud", softness, detail);
            CHECK(detail < last * 1.02);
            last = detail;
            if (!first) first = detail;
        }
        CHECK(last < 0.5 * first);
    }
    r.done();
}

TEST("engine/each of eight planets in a scene wears a crust and colors of its own") {
    constexpr int kWidth = 320, kHeight = 240;
    Rig r;
    Engine& e = r.engine;
    ImpactParams p;
    p.particleCount = kParticles;
    for (int k = 0; k < WORLDS; ++k) {
        PlacedBody b;
        b.mass = 0.6f;
        b.pos = {5 * std::cos(k * 0.7853982f), 5 * std::sin(k * 0.7853982f), 0};
        p.bodies.push_back(b);
    }
    e.post([=](Engine& g) {
        g.setParams(p);
        g.setOverlays(0);
        g.setSoftness(0);
        g.setViewMode(VIEW_MATERIAL);
        g.snap(CameraSnap::Top);
    });
    r.frames(400);
    auto shows = [&](bool worlds) {
        e.post([=](Engine& g) { g.setWorlds(worlds); });
        r.frames(100);
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    const auto balls = shows(false), crust = shows(true);
    CHECK(samePicture(balls, shows(false), 1) && samePicture(crust, shows(true), 1));
    // Each lies in an eighth of the picture, as seen from its middle. The core shines blue through the middle of all of them.
    double color[WORLDS][3]{}, change[WORLDS]{}, dots[WORLDS]{};
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) {
            const size_t i = 4 * size_t(y * kWidth + x);
            if (crust[i] + crust[i + 1] + crust[i + 2] < 60) continue;
            const double angle = std::atan2(0.5 * kHeight - y, x - 0.5 * kWidth);
            const int k = int(std::lround(angle / 0.7853982) + WORLDS) % WORLDS;
            const SceneBody& body = e.scene().bodies[size_t(k)];
            float cx = 0, cy = 0, away = 1;
            if (!e.camera().matrices().project(body.pos, cx, cy, away)) continue;
            if (std::hypot(float(x) - cx, float(y) - cy) < 0.65f * body.radius / e.camera().matrices().pixelSize(away)) continue;
            ++dots[k];
            for (size_t c = 0; c < 3; ++c) color[k][c] += crust[i + c], change[k] += std::abs(int(crust[i + c]) - int(balls[i + c])) / 3.0;
        }
    for (int k = 0; k < WORLDS; ++k) {
        CHECK(dots[k] > 100);
        for (double& c : color[k]) c /= std::max(dots[k], 1.0);
        std::printf("    planet %d: %.0f dots of color %.0f %.0f %.0f, %.1f of 255 between crust and balls\n", k, dots[k], color[k][0], color[k][1], color[k][2],
                    change[k] / std::max(dots[k], 1.0));
        CHECK(change[k] / std::max(dots[k], 1.0) > 4);
        for (int j = 0; j < k; ++j) CHECK(std::abs(color[k][0] - color[j][0]) + std::abs(color[k][1] - color[j][1]) + std::abs(color[k][2] - color[j][2]) > 15);
    }
    r.done();
}

TEST("engine/full softness lists nothing, however long it stays, and the planets come back whole") {
    Rig r;
    Engine& e = r.engine;
    e.post([](Engine& g) { g.setOverlays(0); });
    auto rests = [&](float softness, int atLeast) {
        e.post([=](Engine& g) { g.setSoftness(softness); });
        r.frames(atLeast);
        for (int i = 0; i < 2000 && r.step(); ++i) {}
        return e.readPixels();
    };
    const auto hard = rests(0, 100);
    rests(1, 600);
    CHECK(samePicture(rests(0, 100), hard));
    r.done();
}

TEST("engine/the smallest Theia with next to no iron has a crust and can be cut open") {
    Rig r;
    Engine& e = r.engine;
    ImpactParams p = angled(45);
    p.particleCount = 2048;
    p.massRatio = 0.02f;
    p.coreFraction = 0.05f;
    e.post([=](Engine& g) {
        g.setParams(p);
        g.setOverlays(0);
    });
    auto shows = [&](bool worlds, bool cut) {
        e.post([=](Engine& g) {
            g.setWorlds(worlds);
            g.setCutOpen(cut);
        });
        r.frames(200);
        return e.readPixels();
    };
    // One broken number blackens the whole picture through the bloom.
    auto covered = [](const std::vector<uint8_t>& px) {
        size_t n = 0;
        for (size_t i = 0; i < px.size(); i += 4) n += px[i] + px[i + 1] + px[i + 2] > 12;
        return double(n);
    };
    for (bool cut : {false, true}) {
        const double balls = covered(shows(false, cut)), real = covered(shows(true, cut));
        std::printf("    %.0f dots of balls, %.0f of real planets\n", balls, real);
        CHECK(balls > 0 && real > 0.6 * balls);
    }
    r.done();
}

TEST("engine/shock waves and the shock inside are drawn each by itself, and nothing stays behind") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(1.0));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    e.post([](Engine& g) {
        g.scrubTo(0.78);  // the front is on its way through Earth
        g.setOverlays(0);
        g.setShockInside(false);
    });
    r.arrive();
    auto shows = [&](bool waves, bool inside) {
        e.post([=](Engine& g) {
            g.setOverlays(waves ? OVERLAY_SHOCKS : 0u);
            g.setShockInside(inside);
        });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    auto brighter = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {  // pixels of `a`
        size_t n = 0;
        for (size_t i = 0; i < a.size(); i += 4) n += a[i] + a[i + 1] + a[i + 2] > b[i] + b[i + 1] + b[i + 2] + 40;
        return n;
    };
    for (float softness : {0.0f, 0.5f, 1.0f})
        for (bool cut : {false, true}) {
            e.post([=](Engine& g) {
                g.setSoftness(softness);
                g.setCutOpen(cut);
            });
            const auto plain = shows(false, false), waves = shows(true, false), inside = shows(false, true), both = shows(true, true);
            const size_t some = plain.size() / 4 / 400;
            CHECK(brighter(waves, plain) > some);
            CHECK(brighter(inside, plain) > some);
            CHECK(brighter(both, waves) > some);   // the way through the rock is only there when it is asked for
            CHECK(brighter(both, inside) > some);  // and flash, vapor and lit surfaces only with the waves
            CHECK(backAgain(plain, [&] { return shows(false, false); }));
        }

    // Whoever comes from a file may hit Earth in its very center, which has no direction from there.
    SavedRun run = throughFile(r);
    CHECK(run.blasts.size() == 1);
    if (run.blasts.empty()) return;
    const Snapshot& at = run.moments[e.recorder().indexAt(units::fromHours(0.78))];
    for (const Clump& c : at.clumps)
        if (c.kind == ClumpKind::Earth) run.blasts[0].center = toFloat(c.pos);
    run.blasts[0].time = at.time - 0.8;  // long enough ago for the vapor to reach beyond the surface
    run.playhead = at.time;
    open(r, run);
    e.post([](Engine& g) {
        g.setSoftness(0);
        g.setCutOpen(false);
    });
    r.frames(400);
    const auto plain = shows(false, false), waves = shows(true, false);
    size_t lit = 0, missing = 0;
    for (size_t i = 0; i < plain.size(); i += 4) {
        const bool was = plain[i] + plain[i + 1] + plain[i + 2] > 60, is = waves[i] + waves[i + 1] + waves[i + 2] > 30;
        lit += was;
        missing += was && !is;
    }
    std::printf("    a blast in the center of Earth: %zu of %zu bright dots went dark\n", missing, lit);
    CHECK(lit > plain.size() / 4 / 20 && missing * 100 < lit);
    r.done();
}

// While a front goes through a particle, what is noted of it changes from moment to moment. The picture of a run knows as much
// of that as the picture of its replay.
TEST("engine/the flash of a hit is as bright live as played back") {
    for (const double hours : {0.71, 0.85}) {
        Rig r;
        Engine& e = r.engine;
        e.post([](Engine& g) { g.setOverlays(OVERLAY_SHOCKS); });
        r.launch();
        CHECK(r.until([&] { return e.published().telemetry.hours >= hours; }));
        e.post([](Engine& g) {
            g.pause();
            g.snap(CameraSnap::Manual);
        });
        r.frames(3);
        e.waitForAnalysis();
        const auto resting = [&] {
            for (int i = 0; i < 2000 && r.step(); ++i) {}
            return e.readPixels();
        };
        const auto live = resting();
        const double at = r.telemetry().hours;
        e.post([=](Engine& g) { g.scrubTo(at); });
        r.frames(20);
        const auto played = resting();
        e.post([](Engine& g) { g.setOverlays(0); g.setShockInside(false); });
        const auto dark = resting();
        double apart = 0, flash = 0;
        for (size_t i = 0; i < live.size(); ++i) {
            apart += std::abs(int(live[i]) - int(played[i]));
            flash += std::abs(int(played[i]) - int(dark[i]));
        }
        std::printf("    at %.3f h live and played back are %.2f of 255 apart, with and without shocks %.2f\n", at, apart / double(live.size()), flash / double(live.size()));
        CHECK(flash > 0 && apart < 0.1 * flash);
        r.done();
    }
}

TEST("engine/the vapor cloud shines where rock boils, live as in the replay, and nothing stays behind") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(3.0));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    e.post([](Engine& g) { g.setOverlays(0); });
    auto shows = [&](bool cloud) {
        e.post([=](Engine& g) { g.setVapor(cloud); });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    auto red = [](const std::vector<uint8_t>& px) {
        double sum = 0;
        for (size_t i = 0; i < px.size(); i += 4) sum += std::max(int(px[i]) - int(px[i + 2]), 0);
        return sum / double(px.size());
    };
    const auto live = shows(false), liveCloud = shows(true);
    std::printf("    live at 3 h: %.3f of fire without, %.3f with\n", red(live), red(liveCloud));
    CHECK(red(liveCloud) > 1.2 * red(live));
    for (double hours : {0.3, 1.6, 2.2, 2.9}) {
        e.post([=](Engine& g) {
            g.setVapor(false);  // the first picture of this moment has not seen the cloud yet
            g.snap(CameraSnap::Auto);
            g.scrubTo(hours);
        });
        r.arrive();
        const auto balls = shows(false), cloud = shows(true);
        std::printf("    %.1f h: %.3f of fire without, %.3f with\n", hours, red(balls), red(cloud));
        CHECK(backAgain(balls, [&] { return shows(false); }));
        CHECK(backAgain(cloud, [&] { return shows(true); }));
        CHECK(samePicture(balls, cloud) == (hours < 0.5));  // before the impact nothing boils
    }
    // It is there in every color view, in the colors of that view: of Theia and Earth, or of how fast it goes.
    const auto thermal = shows(true);
    for (uint32_t view : {VIEW_VELOCITY, VIEW_MATERIAL, VIEW_PHASE}) {
        e.post([=](Engine& g) { g.setViewMode(view); });
        const auto balls = shows(false), cloud = shows(true);
        const size_t changed = dotsApart(balls, cloud, 8), other = dotsApart(thermal, cloud, 8);
        std::printf("    view %u: the cloud changes %zu dots, %zu are not as in Thermal\n", view, changed, other);
        CHECK(changed > balls.size() / 4 / 50);
        CHECK(other > balls.size() / 4 / 50);
        CHECK(backAgain(balls, [&] { return shows(false); }));
    }
    e.post([](Engine& g) {
        g.setViewMode(VIEW_THERMAL);
        g.setSoftness(1);
    });
    const auto glow = shows(false), softCloud = shows(true);
    // The halo around a bright planet is red as well, however much it changes. A cloud covers more ground.
    const auto fiery = [](const std::vector<uint8_t>& px) {
        size_t n = 0;
        for (size_t i = 0; i < px.size(); i += 4) n += int(px[i]) - int(px[i + 2]) > 60;
        return n;
    };
    std::printf("    at full softness: %zu dots of fire without, %zu with\n", fiery(glow), fiery(softCloud));
    CHECK(fiery(softCloud) * 10 > fiery(glow) * 12);  // soft as well, and there
    r.done();
}

TEST("engine/what a hit leaves is a sea of lava that grows a crust as it cools, and nothing stays behind") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(3.0));
    e.post([](Engine& g) {
        g.pause();
        g.setOverlays(0);
        g.setVapor(false);
        g.setSoftness(0);
    });
    r.frames(3);
    e.waitForAnalysis();
    auto shows = [&](bool sea) {
        e.post([=](Engine& g) { g.setSea(sea); });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    for (double hours : {0.3, 2.9}) {
        e.post([=](Engine& g) {
            g.setSea(false);  // the first picture of this moment has not seen it yet
            g.snap(CameraSnap::Auto);
            g.scrubTo(hours);
        });
        r.arrive();
        for (uint32_t view : {VIEW_MATERIAL, VIEW_THERMAL}) {
            e.post([=](Engine& g) { g.setViewMode(view); });
            const auto balls = shows(false), sea = shows(true);
            CHECK(backAgain(balls, [&] { return shows(false); }));
            CHECK(backAgain(sea, [&] { return shows(true); }));
            CHECK(samePicture(balls, sea) == (hours < 0.5));  // before the impact there is none
        }
    }

    // The same crash with as much heat in all of it.
    const SavedRun run = throughFile(r);
    auto half = [](float x) { return ((std::bit_cast<uint32_t>(x) & 0x7FFFFFFFu) >> 13) - (112u << 10); };
    std::vector<double> fire;
    for (float heat : {0.12f, 0.05f, 0.01f}) {
        SavedRun same = run;
        for (Snapshot& m : same.moments) {
            const size_t words = size_t(kParticles) * SNAPSHOT_WORDS;
            auto heated = std::make_shared<uint32_t[]>(words);
            std::copy_n(m.words.get(), words, heated.get());
            for (size_t i = 0; i < words; i += SNAPSHOT_WORDS)
                heated[i + 3] = (heated[i + 3] & 0xFFFFu) | half(heat) << 16;
            m.words = heated;
        }
        open(r, same);
        e.post([](Engine& g) {
            g.setViewMode(VIEW_THERMAL);
            g.setSunlight(false);  // brown rock in the sun is red as well
            g.setShockInside(false);  // the last blow and rock that comes down shine whatever the heat
            g.setDebrisRain(false);
            g.setOverlays(0);
            g.scrubTo(2.9);
        });
        r.frames(400);
        const auto px = shows(true);
        double red = 0;
        for (size_t i = 0; i < px.size(); i += 4) red += std::max(int(px[i]) - int(px[i + 2]), 0);
        fire.push_back(red / double(px.size()));
        std::printf("    %.1f MJ/kg of heat: %.3f of fire\n", heat * 62.6, fire.back());
    }
    CHECK(fire[1] < 0.95 * fire[0] && fire[2] < 0.95 * fire[1]);

    // Without a core that holds together there is no sea, however hot all of it is.
    SavedRun thin = run;
    for (Snapshot& m : thin.moments) {
        const size_t words = size_t(kParticles) * SNAPSHOT_WORDS;
        auto thinned = std::make_shared<uint32_t[]>(words);
        std::copy_n(m.words.get(), words, thinned.get());
        for (size_t i = 0; i < words; i += SNAPSHOT_WORDS) {
            thinned[i + 3] = (thinned[i + 3] & 0xFFFFu) | half(0.12f) << 16;
            thinned[i + 4] = (thinned[i + 4] & 0xFFFF0000u) | half(0.1f);
        }
        m.words = thinned;
    }
    open(r, thin);
    e.post([](Engine& g) {
        g.setViewMode(VIEW_VELOCITY);  // in colors of rock and heat hot balls look like its lava with the sea on
        g.scrubTo(2.9);
    });
    r.frames(400);
    const auto bare = shows(false);
    size_t seen = 0;
    for (size_t i = 0; i < bare.size(); i += 4) seen += std::max({bare[i], bare[i + 1], bare[i + 2]}) > 40;
    std::printf("    %zu dots of thin matter\n", seen);
    CHECK(seen > 200);
    CHECK(samePicture(bare, shows(true), 1));
    r.done();
}

TEST("engine/hot rock that flies on beyond the vapor cloud is there as balls again") {
    Rig r;
    Engine& e = r.engine;
    e.post([](Engine& g) {
        ImpactParams p = angled(20);
        p.velocity = 2.5f;
        p.massRatio = 0.3f;
        p.measuredRock = true;
        g.setParams(p);
    });
    r.launch();
    CHECK(r.runTo(2.5));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    e.post([](Engine& g) {
        g.setOverlays(0);
        g.snap(CameraSnap::Top);
    });
    r.frames(200);
    auto shows = [&](bool cloud) {
        e.post([=](Engine& g) { g.setVapor(cloud); });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    const auto balls = shows(false), cloud = shows(true);
    // Rays that miss even the widest of the boxes around Earth.
    const auto& view = e.camera().matrices();
    const Vec3f from = view.eye - e.scene().earth().pos;
    const float wide = VAPOR_CELL * float(VAPOR_SIDE << (VAPOR_BOXES - 1)) / 2, high = wide * VAPOR_HIGH / VAPOR_SIDE;
    int there = 0, gone = 0;
    for (size_t i = 0; i < balls.size() / 4; ++i) {
        const Vec3f ray = view.rayThrough(float(i % 320) + 0.5f, float(i / 320) + 0.5f);
        float in = 0, out = 1e9f;
        for (auto [o, d, half] : {std::array{from.x, ray.x, wide}, std::array{from.y, ray.y, wide}, std::array{from.z, ray.z, high}}) {
            in = std::max(in, std::min((-half - o) / d, (half - o) / d));
            out = std::min(out, std::max((-half - o) / d, (half - o) / d));
        }
        if (in < out || balls[4 * i] < 40) continue;
        ++there;
        gone += cloud[4 * i] < balls[4 * i] / 2;
    }
    std::printf("    of %d dots with debris out there %d go dark with the cloud on\n", there, gone);
    CHECK(there > 100);
    CHECK(gone < there / 50);
    r.done();
}

TEST("engine/debris rain burns where rock comes down, only when it is on, and nothing stays behind") {
    Rig r;
    Engine& e = r.engine;
    r.launch();
    CHECK(r.runTo(3.0));
    e.post([](Engine& g) { g.pause(); });
    r.frames(3);
    e.waitForAnalysis();
    e.post([](Engine& g) {
        g.setOverlays(0);
        g.setShockInside(false);
    });
    auto shows = [&](bool rain) {
        e.post([=](Engine& g) { g.setDebrisRain(rain); });
        for (int i = 0; i < 2000 && r.step(); ++i) {}  // until the picture rests
        return e.readPixels();
    };
    auto light = [](const std::vector<uint8_t>& px) {
        double sum = 0;
        for (size_t i = 0; i < px.size(); i += 4) sum += px[i] + px[i + 1] + px[i + 2];
        return sum / double(px.size());
    };
    int falling = 0;
    for (double hours : {0.3, 1.6, 2.2, 2.8}) {
        e.post([=](Engine& g) {
            g.setDebrisRain(false);  // the first picture of this moment has not seen it yet
            g.snap(CameraSnap::Auto);
            g.scrubTo(hours);
        });
        r.arrive();
        const auto dry = shows(false), rain = shows(true);
        std::printf("    %.1f h: light %.3f without, %.3f with\n", hours, light(dry), light(rain));
        CHECK(backAgain(dry, [&] { return shows(false); }));
        CHECK(backAgain(rain, [&] { return shows(true); }));
        if (hours < 0.5) CHECK(samePicture(dry, rain));  // before the impact nothing falls
        else falling += !samePicture(dry, rain);
    }
    CHECK(falling == 3);

    // Gas falls without a flame: the same crash with all that flies boiled and on its way down, seen as a cloud and as balls.
    SavedRun run = throughFile(r);
    auto half = [](float x) {
        const uint32_t b = std::bit_cast<uint32_t>(x);
        return std::abs(x) < 1e-4f ? 0u : (((b & 0x7FFFFFFFu) >> 13) - (112u << 10)) | (b >> 31 << 15);
    };
    for (Snapshot& m : run.moments)
        for (const Clump& c : m.clumps) {
            if (c.kind != ClumpKind::Earth) continue;
            for (uint32_t* w = m.words.get(); w < m.words.get() + size_t(kParticles) * SNAPSHOT_WORDS; w += SNAPSHOT_WORDS) {
                w[4] &= 0xFFFFu;  // no landings
                if (halfToFloat(w[4]) > 0.03f) continue;
                const Vec3f v = toFloat(c.vel) - normalize(decodePosition(w[0], w[1]) - toFloat(c.pos)) * 1.4f;
                w[2] = half(v.x) | half(v.y) << 16;
                w[3] = half(v.z) | half(0.5f) << 16;
            }
        }
    open(r, run);
    e.post([](Engine& g) { g.scrubTo(2.2); });
    for (bool cloud : {false, true}) {
        e.post([=](Engine& g) { g.setVapor(cloud); });
        r.frames(400);
        const auto dry = shows(false), rain = shows(true);
        std::printf("    boiled, as %s: light %.3f without, %.3f with\n", cloud ? "a cloud" : "balls", light(dry), light(rain));
        CHECK(samePicture(dry, rain) == cloud);
    }
    r.done();
}

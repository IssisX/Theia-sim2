// Saved runs on storage: what goes into the file comes out again, and a broken file is refused.
#include <sys/resource.h>

#include <algorithm>
#include <csignal>
#include <filesystem>
#include <fstream>

#include "check.h"
#include "core/checksum.h"
#include "core/run_file.h"
#include "core/snapshot.h"

using namespace theia;
namespace fs = std::filesystem;

namespace {

constexpr uint32_t kParticles = 3000;
constexpr size_t kWords = size_t(kParticles) * SNAPSHOT_WORDS;

// A folder of its own that is gone after the test.
struct Folder {
    const fs::path path = fs::temp_directory_path() / "theia-runs-test";
    Folder() {
        fs::remove_all(path);
        fs::create_directory(path);
    }
    ~Folder() { fs::remove_all(path); }
    std::string file(const char* name = "1.run") const { return (path / name).string(); }
};

// Every value differs from every other, so that a mix-up shows.
SavedRun example(size_t moments, bool small = false) {
    float next = 0.123f;
    auto v = [&] { return next += 1.0f; };
    SavedRun r;
    r.params = {v(), v(), v(), v(), v(), v(), v(), v(), 0xFEDCBA9876543210u, kParticles, true, {v(), v(), v()}, {v(), v(), v()}, true, true};
    if (small) r.params.totalMass = kSmallMass;
    else for (const BodyType type : {BodyType::Planet, BodyType::Star, BodyType::Hole}) r.params.bodies.push_back({type, v(), v(), {v(), v(), v()}, {v(), v(), v()}, uint32_t(v())});
    r.baseEnergy = -1.0 / 3;
    r.energyScale = v();
    r.angularScale = v();
    r.shockScale = v();
    r.baseAngular = {v(), 1e-17, v()};
    r.branchedAtHours = v();
    r.interval = 0.2;
    r.playhead = 1.7;
    r.turned[0] = -2.5;
    r.turned[1] = 0.75;
    r.boiled = 4.25;
    r.bookmarks = {{ImpactEvent::Type::PeakImpact, 0.5, v(), v(), {v(), v(), v()}},
                   {ImpactEvent::Type::Recollision, 1.5, v(), v(), {v(), v(), v()}}};
    for (int i = 0; i < 3; ++i) r.blasts.push_back({v(), v(), {v(), v(), v()}, v()});
    for (uint32_t i = 0; i < kParticles; ++i) r.materials.push_back(i % 4);
    const size_t words = size_t(kParticles) * snapshotWords(small);
    for (size_t i = 0; i < moments; ++i) {
        Snapshot s;
        s.time = 0.1 * double(i) + 1e-9;
        s.pinned = i == 3;
        s.fronts = Fronts(i % 3);
        s.watch = {v(), v(), i % 2 == 0, uint32_t(i), {v(), v(), {v(), v(), v()}, v()}};
        s.analyzed = true;
        s.words.reset(new uint32_t[words]);
        for (size_t k = 0; k < words; ++k) s.words[k] = uint32_t(k * 2654435761u + i);
        auto* state = reinterpret_cast<float*>(&s.state);
        for (size_t k = 0; k < sizeof s.state / 4; ++k) state[k] = v();
        s.state.step = 123456789 + uint32_t(i);
        s.outcome = {v(), v(), v(), v(), v(), v(), v(), v(), v(), v(), v(), v(), {v(), v(), v()}};
        for (uint32_t c = 0; c <= i % 3; ++c) {
            Clump b;
            b.id = c + 1;
            b.kind = ClumpKind(c + 2);
            b.count = c * 7;
            b.mass = v();
            b.radius = v();
            b.ironFraction = v();
            b.distance = v();
            b.meanTempK = v();
            b.pos = {v(), v(), v()};
            b.vel = {v(), v(), v()};
            b.orbit = {v(), v(), v(), v(), INFINITY, INFINITY, v(), c == 1};
            b.incoming = c == 2;
            s.clumps.push_back(b);
        }
        r.moments.push_back(s);
    }
    return r;
}

bool same(const Vec3d& a, const Vec3d& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
bool same(const Vec3f& a, const Vec3f& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
bool same(const Clump& a, const Clump& b) {
    const OrbitalElements &o = a.orbit, &q = b.orbit;
    return a.id == b.id && a.kind == b.kind && a.count == b.count && a.mass == b.mass && a.radius == b.radius &&
           a.ironFraction == b.ironFraction && a.distance == b.distance && a.meanTempK == b.meanTempK && same(a.pos, b.pos) &&
           same(a.vel, b.vel) && a.incoming == b.incoming && o.semiMajor == q.semiMajor && o.eccentricity == q.eccentricity &&
           o.inclinationDeg == q.inclinationDeg && o.periapsis == q.periapsis && o.apoapsis == q.apoapsis &&
           o.period == q.period && o.energy == q.energy && o.bound == q.bound;
}
bool same(const Blast& a, const Blast& b) {
    return a.time == b.time && a.power == b.power && same(a.center, b.center) && a.peak == b.peak;
}
bool same(const BlastWatch::Mark& a, const BlastWatch::Mark& b) {
    return a.time == b.time && a.least == b.least && a.rising == b.rising && a.count == b.count && same(a.last, b.last);
}
bool sameWords(const Snapshot& a, const Snapshot& b, size_t words = kWords) {
    return std::memcmp(a.words.get(), b.words.get(), words * 4) == 0;
}

}  // namespace

TEST("runs/a file gives back every value and every particle, even after it was deleted") {
    const Folder folder;
    const SavedRun a = example(20);
    std::atomic<float> progress{0.5f};
    CHECK(writeRun(folder.file(), a, progress) == RunFile::Ok);
    CHECK(progress == 1.0f);
    SavedRun b;
    CHECK(readRun(folder.file(), b) == RunFile::Ok);
    fs::remove(folder.file());

    const ImpactParams &p = a.params, &q = b.params;
    CHECK(p.angleDeg == q.angleDeg && p.velocity == q.velocity && p.massRatio == q.massRatio && p.coreFraction == q.coreFraction);
    CHECK(p.totalMass == q.totalMass && p.coolingBoost == q.coolingBoost && p.seed == q.seed && p.particleCount == q.particleCount);
    CHECK(p.targetSpin == q.targetSpin && p.impactorSpin == q.impactorSpin && p.shockEngine == q.shockEngine && p.measuredRock == q.measuredRock);
    CHECK(p.custom == q.custom && same(p.customPos, q.customPos) && same(p.customVel, q.customVel));
    CHECK(p.bodies.size() == 3 && q.bodies.size() == 3);
    for (size_t i = 0; i < q.bodies.size(); ++i) {
        const PlacedBody &c = p.bodies[i], &d = q.bodies[i];
        CHECK(c.type == d.type && c.mass == d.mass && c.coreFraction == d.coreFraction && same(c.pos, d.pos) && same(c.vel, d.vel) && c.told == d.told && c.told > 0);
    }
    CHECK(a.baseEnergy == b.baseEnergy && a.energyScale == b.energyScale && a.angularScale == b.angularScale);
    CHECK(a.shockScale == b.shockScale && same(a.baseAngular, b.baseAngular) && a.branchedAtHours == b.branchedAtHours);
    CHECK(a.interval == b.interval && a.playhead == b.playhead && a.materials == b.materials);
    CHECK(a.turned[0] == b.turned[0] && a.turned[1] == b.turned[1] && a.boiled == b.boiled);
    CHECK(b.bookmarks.size() == 2 && b.moments.size() == 20);
    for (size_t i = 0; i < b.bookmarks.size(); ++i) {
        const ImpactEvent &e = a.bookmarks[i], &f = b.bookmarks[i];
        CHECK(e.type == f.type && e.time == f.time && e.power == f.power && e.massLunar == f.massLunar && same(e.position, f.position));
    }
    CHECK(b.blasts.size() == 3);
    for (size_t i = 0; i < b.blasts.size(); ++i) CHECK(same(a.blasts[i], b.blasts[i]));
    for (size_t i = 0; i < b.moments.size(); ++i) {
        const Snapshot &s = a.moments[i], &t = b.moments[i];
        CHECK(s.time == t.time && s.pinned == t.pinned && s.fronts == t.fronts && t.analyzed && !t.spilled && sameWords(s, t));
        Outcome kept = s.outcome;
        kept.drift = t.outcome.drift;  // not kept either, but found again: see below
        CHECK(std::memcmp(&kept, &t.outcome, sizeof kept) == 0 && same(s.watch, t.watch));
        CHECK(s.clumps.size() == t.clumps.size());
        for (size_t c = 0; c < t.clumps.size(); ++c) CHECK(same(s.clumps[c], t.clumps[c]));
        // Not kept: how far the solver was inside a cycle, and its work on snapshots.
        gpu::SimState u = s.state;
        u.dtCandidate = 0;
        u.openKick = u.velocityKeep = u.snapNext = u.snapInterval = u.cycleTime = 0;
        u.snapCount = u.snapAck = u.dispatchX = u.dispatchY = u.dispatchZ = u.snapSlot = 0;
        CHECK(std::memcmp(&u, &t.state, sizeof u) == 0);
    }
    // The recorder takes the moments over and goes on behind them.
    Recorder r;
    r.reset(kParticles, {64 * kWords * 4, folder.path.string(), 200 * kWords * 4}, b.interval);
    r.adopt(b.moments);
    b.moments.clear();
    const std::vector<uint32_t> words(kWords, 7);
    r.append(5.0, {}, words.data());
    CHECK(r.size() == 21 && r.endTime() == 5.0 && r.interval() == 0.2 && r.find(r[4].serial) == &r[4]);
    for (size_t i = 0; i < 20; ++i) {
        r.rest(r[i]);
        r.prefetch(i);
        CHECK(sameWords(r[i], a.moments[i]) && (i == 0 || r[i].serial > r[i - 1].serial));
    }
    CHECK(r[20].serial > r[19].serial && r[20].words[5] == 7);
}

TEST("runs/a file does not hold how the middle of a scene moves, but it is found again") {
    const Folder folder;
    std::atomic<float> progress;
    for (const int moments : {1, 2, 3, 7}) {
        SavedRun a = example(size_t(moments));
        double t = 0;
        for (Snapshot& s : a.moments) {
            s.time = t += 0.1 + 0.05 * double(&s - a.moments.data());
            s.outcome.middle = {moments > 2 ? t * t : 5 * t, 3 * t, 1};
            s.outcome.wholePercent = s.outcome.swallowedPercent = 0;
        }
        CHECK(writeRun(folder.file(), a, progress) == RunFile::Ok);
        SavedRun b;
        CHECK(readRun(folder.file(), b) == RunFile::Ok && b.moments.size() == size_t(moments));
        for (const Snapshot& s : b.moments) {
            const Vec3d is = s.outcome.drift, should = moments > 2 ? Vec3d{2 * s.time, 3, 0} : moments > 1 ? Vec3d{5, 3, 0} : Vec3d{};
            CHECK_LT(length(is - should), 1e-9);
        }
        // While nothing is loose yet, the bodies tell it better.
        Clump hole = a.moments[0].clumps[0], heavy = hole, light = hole;
        hole.kind = ClumpKind::Hole;
        heavy.mass = 3, heavy.vel = {8, 0, 0}, light.mass = 1, light.vel = {0, 4, 0};
        a.moments[0].clumps = {hole, heavy, light};
        a.moments[0].outcome.wholePercent = 60, a.moments[0].outcome.swallowedPercent = 40;
        CHECK(writeRun(folder.file(), a, progress) == RunFile::Ok);
        CHECK(readRun(folder.file(), b) == RunFile::Ok);
        CHECK_LT(length(b.moments[0].outcome.drift - Vec3d{6, 1, 0}), 1e-9);
    }
}

TEST("runs/moments of small worlds bring the stress in their rock along") {
    const Folder folder;
    std::atomic<float> progress;
    constexpr size_t kAll = size_t(kParticles) * snapshotWords(true);
    static_assert(kAll > kWords);
    const SavedRun a = example(5, true);
    CHECK(writeRun(folder.file(), a, progress) == RunFile::Ok);
    SavedRun b;
    CHECK(readRun(folder.file(), b) == RunFile::Ok);
    CHECK(b.params.small() && b.moments.size() == 5);
    Recorder r;
    r.reset(kParticles, {64 * kAll * 4, folder.path.string(), 200 * kAll * 4}, b.interval, snapshotWords(true));
    r.adopt(b.moments);
    b.moments.clear();
    const std::vector<uint32_t> seen(kWords, 7), stress(kAll - kWords, 9);
    r.append(5.0, {}, seen.data(), {}, stress.data());
    CHECK(r.size() == 6);
    for (size_t i = 0; i < r.size(); ++i) {
        r.rest(r[i]);
        r.prefetch(i);
        if (i < 5) CHECK(sameWords(r[i], a.moments[i], kAll));
    }
    CHECK(r[5].words[0] == 7 && r[5].words[kWords - 1] == 7 && r[5].words[kWords] == 9 && r[5].words[kAll - 1] == 9);

    // Moments of the other length are no moments of these worlds, even where both fill as many pages.
    for (const bool small : {false, true}) {
        CHECK(writeRun(folder.file(), example(2, small), progress) == RunFile::Ok);
        std::fstream file(folder.file(), std::ios::binary | std::ios::in | std::ios::out);
        const uint32_t other = snapshotWords(!small);
        file.seekp(16).write(reinterpret_cast<const char*>(&other), 4);
        file.close();
        CHECK(readRun(folder.file(), b) == RunFile::Unreadable);
    }
}

TEST("runs/after a file was opened, going back into a hit counts it as before") {
    // The second hit in the new course is only told apart from the first by what the power had been before the moment.
    const double before[] = {0, 0.003, 0.0025}, dropped[] = {0.0038}, fresh[] = {0.0018, 0.005};
    SavedRun a = example(4);
    a.blasts.clear();
    BlastWatch watch;
    double time = 1;
    auto feed = [&](BlastWatch& w, const auto& powers, std::vector<Blast>& blasts) {
        for (const double power : powers) w.feed(time += 0.01, power, {}, 0.004, blasts);
    };
    feed(watch, before, a.blasts);
    a.moments[2].watch = watch.mark(a.blasts);
    const double then = time;
    feed(watch, dropped, a.blasts);
    CHECK(a.blasts.size() == 1 && a.blasts[0].power == 0.0038);

    const Folder folder;
    std::atomic<float> progress;
    CHECK(writeRun(folder.file(), a, progress) == RunFile::Ok);
    SavedRun b;
    CHECK(readRun(folder.file(), b) == RunFile::Ok);
    BlastWatch other;
    other.goBack(b.moments[2].watch, b.blasts);
    CHECK(b.blasts.size() == 1 && b.blasts[0].power == 0.003);
    CHECK_NEAR(b.blasts[0].peak, then - 0.01, 1e-12);
    time = then;
    feed(other, fresh, b.blasts);
    CHECK(b.blasts.size() == 2 && b.blasts[0].power == 0.003 && b.blasts[1].power == 0.005);
}

TEST("runs/with little room a long recording keeps moments from all of it") {
    const Folder folder;
    std::atomic<float> progress;
    const uint64_t block = (kWords * 4 + 65535) / 65536 * 65536;
    CHECK(writeRun(folder.file(), example(100), progress, 21 * block + 5) == RunFile::Ok);
    SavedRun r;
    CHECK(readRun(folder.file(), r) == RunFile::Ok);
    CHECK(r.moments.size() > 14 && r.moments.size() <= 21);
    CHECK_NEAR(r.moments.front().time, 0, 1e-8);
    CHECK_NEAR(r.moments.back().time, 9.9, 1e-8);
    size_t pinned = 0;
    for (size_t i = 0; i < r.moments.size(); ++i) {
        const size_t was = size_t(std::lround(r.moments[i].time * 10));
        CHECK(r.moments[i].words[1] == uint32_t(2654435761u + was) && r.moments[i].words[kWords - 1] == uint32_t((kWords - 1) * 2654435761u + was));
        pinned += r.moments[i].pinned && was == 3;
        if (i) CHECK(r.moments[i].time > r.moments[i - 1].time && r.moments[i].time < r.moments[i - 1].time + 0.8);
    }
    CHECK(pinned == 1);
    // More marked moments than room: evenly spread ones are worth more, and a run without marks more than none.
    SavedRun marked = example(100);
    for (size_t i = 1; i < 30; ++i) marked.moments[i].pinned = true;
    CHECK(writeRun(folder.file(), marked, progress, 21 * block + 5) == RunFile::Ok);
    CHECK(readRun(folder.file(), r) == RunFile::Ok);
    CHECK(r.moments.size() > 14 && r.moments.size() <= 21);
    for (size_t i = 1; i < r.moments.size(); ++i) CHECK(r.moments[i].time < r.moments[i - 1].time + 0.8);
    CHECK(writeRun(folder.file(), example(100), progress, 2 * block) == RunFile::Ok);
    CHECK(readRun(folder.file(), r) == RunFile::Ok && r.moments.size() == 2);
    CHECK_NEAR(r.moments.back().time, 9.9, 1e-8);
    CHECK(writeRun(folder.file("2.run"), example(100), progress, block) == RunFile::NoRoom);
    CHECK(!fs::exists(folder.file("2.run")));
}

TEST("runs/a full phone is told apart from a broken one, and nothing is left behind") {
    const Folder folder;
    std::atomic<float> progress;
    // The kernel refuses to let files grow past this, as it does on a full disk.
    rlimit old{};
    getrlimit(RLIMIT_FSIZE, &old);
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    rlimit tight = old;
    tight.rlim_cur = 300000;
    setrlimit(RLIMIT_FSIZE, &tight);
    const RunFile result = writeRun(folder.file(), example(20), progress);
    setrlimit(RLIMIT_FSIZE, &old);
    std::signal(SIGXFSZ, handler);
    CHECK(result == RunFile::NoRoom);
    CHECK(fs::is_empty(folder.path));
    CHECK(writeRun(folder.file("no/such/folder"), example(2), progress) == RunFile::Failed);
    CHECK(writeRun(folder.file(), SavedRun{}, progress) == RunFile::Failed);
    CHECK(fs::is_empty(folder.path));
}

// The file as an older version of the app has written the run: without the values that came later.
std::string olderFile(std::string file, uint32_t version, const SavedRun& a) {
    constexpr size_t kHeader = 56;
    auto at = [&](size_t offset, auto& v, bool put) {
        if (put) std::memcpy(file.data() + offset, &v, sizeof v);
        else std::memcpy(&v, file.data() + offset, sizeof v);
    };
    uint64_t count, firstBlock;
    at(24, count, false);
    at(32, firstBlock, false);
    std::vector<double> values(count);
    std::memcpy(values.data(), file.data() + kHeader, count * sizeof(double));
    auto drop = [&](double first, int before, size_t howMany) {  // every value is there only once
        const auto it = std::find(values.begin(), values.end(), first);
        CHECK(it != values.end());
        if (it != values.end()) values.erase(it - before, it - before + ptrdiff_t(howMany));
    };
    for (const PlacedBody& b : a.params.bodies) drop(b.told, 0, 1);
    // Room for four holes, before planets came to stand beside stars and met them, and nothing about who is meeting whom.
    for (const Snapshot& s : a.moments) {
        if (version >= 9) break;
        const auto it = std::find(values.begin(), values.end(), double(s.state.living));
        constexpr ptrdiff_t kNow = 3 + 19 * MAX_POINTS + 4 * MAX_TOUCHES;
        CHECK(values.end() - it > kNow && it[2] == MAX_POINTS && it[kNow - 1] == double(s.state.hole[MAX_POINTS - 1].met));
        it[2] = MAX_HOLES;
        values.erase(it + 3 + 18 * MAX_HOLES, it + kNow);
    }
    if (version < 8) {
        drop(a.params.impactorSpin, -3, 1 + 9 * a.params.bodies.size());  // the scene, and what each moment says about it
        drop(a.boiled, 0, 1);
        for (const Snapshot& s : a.moments) {
            drop(s.state.living, 0, 3 + 18 * MAX_HOLES);
            drop(s.outcome.wholePercent, 0, 5);
        }
    }
    if (version < 7) drop(a.params.impactorSpin, -2, 1);  // the measured rock
    if (version < 6) {
        drop(a.params.impactorSpin, -1, 1);  // the shock engine, and what each moment says about it
        for (const Snapshot& s : a.moments) drop(s.state.engines, 0, 1);
    }
    if (version < 5) drop(a.turned[0], 0, 2);
    if (version < 4) {
        for (const Snapshot& s : a.moments) {
            drop(s.state.frontX, 0, 3);
            drop(s.watch.time, 0, 10);
        }
        for (const Blast& b : a.blasts) drop(b.peak, 0, 1);
    }
    if (version < 3) {
        drop(a.blasts[0].time, 1, 1 + 5 * a.blasts.size());
        for (const Snapshot& s : a.moments) {
            drop(s.state.frontPower, 0, 1);
            drop(s.state.timeHi, 1, 1);  // how fronts were noted
        }
    }
    if (version < 2) drop(a.params.targetSpin, 0, 2);
    file.replace(kHeader, count * sizeof(double) + kParticles,
                 std::string(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(double)) +
                     file.substr(kHeader + count * sizeof(double), kParticles) +
                     std::string((count - values.size()) * sizeof(double), '\0'));
    count = values.size();
    const size_t bytes = count * sizeof(double) + kParticles;
    CHECK(kHeader + bytes <= firstBlock);
    uint64_t sum = checksum(file.data() + kHeader, bytes);
    at(8, version, true);
    at(24, count, true);
    at(48, sum, true);
    return file;
}

TEST("runs/files of every older version still open") {
    const Folder folder;
    std::atomic<float> progress;
    const SavedRun a = example(3);
    CHECK(writeRun(folder.file(), a, progress) == RunFile::Ok);
    std::ifstream in(folder.file(), std::ios::binary);
    const std::string file((std::istreambuf_iterator<char>(in)), {});
    for (const uint32_t version : {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u}) {
        std::ofstream(folder.file("old"), std::ios::binary) << olderFile(file, version, a);
        SavedRun b;
        CHECK(readRun(folder.file("old"), b) == RunFile::Ok);
        if (b.moments.size() != 3) continue;
        // 1: from before planets could turn.
        CHECK(b.params.targetSpin == (version < 2 ? 0 : a.params.targetSpin));
        CHECK(b.params.impactorSpin == (version < 2 ? 0 : a.params.impactorSpin));
        CHECK(b.params.seed == a.params.seed && same(b.params.customVel, a.params.customVel) && b.playhead == a.playhead);
        CHECK(b.materials == a.materials && b.moments.size() == 3 && sameWords(b.moments[2], a.moments[2]));
        CHECK(b.moments[2].outcome.peakTempK == a.moments[2].outcome.peakTempK && b.moments[2].clumps.size() == 3);
        const gpu::SimState &is = b.moments[2].state, &was = a.moments[2].state;
        for (const PlacedBody& body : b.params.bodies) CHECK(body.told == 0);  // 9: from before it was noted who goes by whom
        if (version >= 8) CHECK(b.params.bodies.size() == 3 && same(b.params.bodies[2].vel, a.params.bodies[2].vel) && is.living == was.living && b.boiled == a.boiled);
        if (version == 9) {
            for (uint32_t k = 0; k < MAX_POINTS; ++k) CHECK(is.hole[k].mass == was.hole[k].mass && is.hole[k].met == was.hole[k].met);
        } else if (version == 8) {  // 8: as the first build with scenes wrote it
            for (uint32_t k = 0; k < MAX_POINTS; ++k)
                CHECK(is.hole[k].mass == (k < MAX_HOLES ? was.hole[k].mass : 0) && is.hole[k].feeding == (k < MAX_HOLES ? was.hole[k].feeding : 0) && is.hole[k].met == 0);
            for (const gpu::Touch& t : is.touch) CHECK(t.end == 0);
        } else {  // 7: from before scenes
            CHECK(b.params.bodies.empty() && is.living == kParticles && is.hole[0].mass == 0 && b.boiled == 0);
        }
        CHECK(b.params.measuredRock == (version >= 7));  // 6: from before there was any
        CHECK(b.params.shockEngine == (version >= 6) && b.moments[2].state.engines == (version < 6 ? ENGINE_USUAL : a.moments[2].state.engines));  // 5: from before there was another
        CHECK(b.turned[0] == (version < 5 ? 0 : a.turned[0]) && b.turned[1] == (version < 5 ? 0 : a.turned[1]));  // 4: from before the crust came along
        if (version >= 4) {
            CHECK(b.blasts.size() == 3 && b.blasts[1].peak == a.blasts[1].peak && b.moments[2].state.frontX == a.moments[2].state.frontX);
            CHECK(b.moments[2].watch.time == a.moments[2].watch.time && b.moments[2].watch.count == a.moments[2].watch.count);
            continue;
        }
        for (const Snapshot& s : b.moments) {
            CHECK(s.state.frontX == 0 && s.watch.time == s.time);
            CHECK(s.watch.count == size_t(std::count_if(b.blasts.begin(), b.blasts.end(), [&](const Blast& e) { return e.time < s.time; })));
        }
        for (const Blast& e : b.blasts) CHECK(e.peak > e.time && e.peak < e.time + 0.1);
        if (version == 3) {  // 3: from before it was known where the fronts are, and when they were strongest
            CHECK(b.blasts.size() == 3);
            for (size_t i = 0; i < b.blasts.size(); ++i)
                CHECK(b.blasts[i].time == a.blasts[i].time && b.blasts[i].power == a.blasts[i].power);
            for (size_t i = 0; i < 3; ++i)
                CHECK(b.moments[i].fronts == a.moments[i].fronts && b.moments[i].state.frontPower == a.moments[i].state.frontPower);
            continue;
        }
        // 2: from before shock fronts were noted. A blast for every hit that was marked.
        for (const Snapshot& s : b.moments) CHECK(s.fronts == Fronts::None && s.state.frontPower == 0);
        CHECK(b.blasts.size() == 2);
        for (size_t i = 0; i < b.blasts.size(); ++i)
            CHECK(std::abs(b.blasts[i].time - a.bookmarks[i].time) < 0.1 && same(b.blasts[i].center, a.bookmarks[i].position));
    }
}

TEST("runs/damaged and foreign files are refused") {
    const Folder folder;
    std::atomic<float> progress;
    CHECK(writeRun(folder.file(), example(3), progress) == RunFile::Ok);
    std::ifstream in(folder.file(), std::ios::binary);
    const std::string good((std::istreambuf_iterator<char>(in)), {});
    SavedRun r;
    auto opens = [&](const std::string& content) {
        std::ofstream(folder.file("x"), std::ios::binary) << content;
        const RunFile result = readRun(folder.file("x"), r);
        CHECK(result == RunFile::Ok || r.moments.empty());
        return result == RunFile::Ok;
    };
    CHECK(opens(good));
    CHECK(readRun(folder.file("missing"), r) == RunFile::Unreadable && r.moments.empty());
    CHECK(!opens("") && !opens("THEIARUN") && !opens(std::string(good.size(), '\0')));
    CHECK(!opens(good.substr(0, good.size() - 1)) && !opens(good + "x") && !opens(good.substr(0, 1000)));
    int opened = 0;
    for (size_t at = 0; at < 56 + 2000; at += at < 56 ? 1 : 97) {  // the header, and samples of what follows it
        std::string bad = good;
        bad[at] = char(bad[at] ^ 0x41);
        opened += opens(bad);
    }
    CHECK(opened == 0);
}

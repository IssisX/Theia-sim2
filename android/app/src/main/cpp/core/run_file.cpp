#include "core/run_file.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include "core/checksum.h"
#include "core/log.h"
#include "core/snapshot.h"

namespace theia {
namespace {

// Runs saved by one version of the app must open in every later one. Whatever changes below, in the snapshot
// format or in the meaning of a value takes a new number here, and a way to read the old one.
// 2: how fast the bodies turn. Before it, none did.
// 3: when a shock last went through a particle. Before it, the heating by viscosity stood in that place.
// 4: that shock with a longer memory, where the fronts are, and where the watch for blasts stood at each moment.
// 5: how far the planets had turned on the setup page. Before it, their crust began where it was made.
// 6: the shock engine: whether it goes on with it, and at each moment which engines had calculated the run so far.
//    Before it, there was only the usual one.
// 7: whether rock and iron are the measured ones. Before it, they never were.
// 8: scenes: their bodies, how long their stars had boiled on the setup page, and at each moment the black holes, how many
//    particles are left, how much is whole or swallowed.
//    Before it, every run was a crash of two planets.
// 9: at each moment which bodies of a scene were about to touch, or did so, and how much of a star its planets had run into.
//    Before it, no planet stood beside a star, and only those that still have to touch are found when the run goes on.
// 10: what each body of a scene was told to do about which other one. Before it, places and speeds tell that.
// 11: galaxies. Their models in core/galaxy.cpp tell which particle is what, so their masses need a new number too.
// Moments of small worlds are longer, see core/snapshot.h. No version had them shorter, and the header says how long.
constexpr uint32_t kVersion = 11;
constexpr char kMagic[8] = {'T', 'H', 'E', 'I', 'A', 'R', 'U', 'N'};
constexpr double kPeaksLater = 0.06;                 // code time from the first touch, in files that do not tell
constexpr uint64_t kAlign = 65536;                  // moments begin on a page, however large pages are
constexpr uint64_t kMostInfo = uint64_t(64) << 20;
constexpr size_t kSyncEvery = size_t(64) << 20;

// The file: this, the values, the materials (a byte each), then the moments, each in a block of its own.
struct Header {
    char magic[8];
    uint32_t version, particles, words, moments;
    uint64_t values, firstBlock, blockBytes, checksum;  // the checksum covers all between header and first block
};
static_assert(sizeof(Header) == 56);

uint64_t aligned(uint64_t bytes) { return (bytes + kAlign - 1) / kAlign * kAlign; }

// Goes through the same list of values whether it writes or reads, so the two cannot differ.
class Values {
public:
    std::vector<double> list;
    bool reading = false, ok = true;
    uint32_t version = kVersion;

    template <class T> void operator()(T& v) {
        if (!reading) list.push_back(double(v));
        else if (at_ < list.size()) v = T(list[at_++]);
        else ok = false;
    }
    void operator()(Vec3f& v) { each(v.x, v.y, v.z); }
    void operator()(Vec3d& v) { each(v.x, v.y, v.z); }
    template <class... T> void each(T&... v) { ((*this)(v), ...); }
    template <class T> void size(std::vector<T>& v, uint32_t most) {
        uint32_t n = uint32_t(v.size());
        (*this)(n);
        ok &= n <= most;
        if (reading) v.resize(ok ? n : 0);
    }
    bool complete() const { return ok && at_ == list.size(); }

private:
    size_t at_ = 0;
};

void describe(Values& v, ImpactParams& p) {
    uint32_t seed[2] = {uint32_t(p.seed), uint32_t(p.seed >> 32)};  // a double does not hold 64 bits
    v.each(p.angleDeg, p.velocity, p.massRatio, p.coreFraction, p.totalMass, p.coolingBoost, seed[0], seed[1],
           p.particleCount, p.custom, p.customPos, p.customVel);
    if (v.version >= 2) v.each(p.targetSpin, p.impactorSpin);
    if (v.version >= 6) v(p.shockEngine);
    if (v.version >= 7) v(p.measuredRock);
    p.seed = uint64_t(seed[1]) << 32 | seed[0];
    if (v.version < 8) return;
    v.size(p.bodies, kMostBodies);
    for (PlacedBody& b : p.bodies) {
        v.each(b.type, b.mass, b.coreFraction, b.pos, b.vel);
        if (v.version >= 10) v(b.told);
        v.ok &= b.type <= BodyType::Galaxy;
    }
}

void describe(Values& v, gpu::SimState& s) {
    v.each(s.timeHi, s.timeLo, s.dt, s.dtPrev, s.step, s.lastCycle, s.approachEnd, s.approachStep);
    v.each(s.kinetic, s.internal, s.potential, s.radiated, s.radiatedLo, s.dissipated, s.dissipatedLo);
    v.each(s.angX, s.angY, s.angZ, s.momX, s.momY, s.momZ, s.shockX, s.shockY, s.shockZ, s.shockPower);
    v.each(s.peakTempK, s.peakDensity, s.maxSpeed, s.vaporMass, s.meltMass);
    if (v.version >= 3) v(s.frontPower);
    if (v.version >= 4) v.each(s.frontX, s.frontY, s.frontZ);
    if (v.version >= 6) v(s.engines);
    else s.engines = ENGINE_USUAL;
    if (v.version < 8) return;
    uint32_t holes = MAX_POINTS;
    v.each(s.living, s.holesAhead, holes);
    v.ok &= holes <= MAX_POINTS;
    for (uint32_t k = 0; v.ok && k < holes; ++k) {
        gpu::Hole& h = s.hole[k];
        v.each(h.x, h.y, h.z, h.mass, h.vx, h.vy, h.vz, h.horizon, h.ax, h.ay, h.az, h.reach);
        v.each(h.swallowed, h.heat, h.spinX, h.spinY, h.spinZ, h.feeding);
    }
    if (v.version < 9) return;
    for (gpu::Touch& t : s.touch) v.each(t.at, t.end, t.step, t.who);
    for (gpu::Hole& h : s.hole) v(h.met);
}

void describe(Values& v, Outcome& o) {
    v.each(o.planetMass, o.planetRadius, o.rocheLimit, o.diskMassLunar, o.diskIronFraction, o.escapingPercent,
           o.moonSeedMassLunar, o.peakTempK, o.escapeSpeed, o.extent);
    if (v.version >= 8) v.each(o.wholePercent, o.swallowedPercent, o.middle);
}

void describe(Values& v, Clump& c) {
    OrbitalElements& o = c.orbit;
    v.each(c.id, c.kind, c.count, c.mass, c.radius, c.ironFraction, c.distance, c.meanTempK, c.pos, c.vel, c.incoming);
    v.each(o.semiMajor, o.eccentricity, o.inclinationDeg, o.periapsis, o.apoapsis, o.period, o.energy, o.bound);
}

void describe(Values& v, Blast& b) {
    v.each(b.time, b.power, b.center);
    if (v.version >= 4) v(b.peak);
    else b.peak = b.time + kPeaksLater;
}

// Everything but the materials and the particles. When reading, the moments must have their number.
void describe(Values& v, SavedRun& r) {
    describe(v, r.params);
    v.each(r.baseEnergy, r.energyScale, r.angularScale, r.shockScale, r.baseAngular, r.branchedAtHours, r.interval, r.playhead);
    if (v.version >= 5) v.each(r.turned[0], r.turned[1]);
    if (v.version >= 8) v(r.boiled);
    v.size(r.bookmarks, 65536);
    for (ImpactEvent& e : r.bookmarks) v.each(e.type, e.time, e.power, e.massLunar, e.position);
    if (v.version >= 3) {
        v.size(r.blasts, 65536);
        for (Blast& b : r.blasts) describe(v, b);
    } else {
        for (const ImpactEvent& e : r.bookmarks) r.blasts.push_back({e.time - kPeaksLater, 0.6 * e.power, e.position, e.time});
    }
    for (Snapshot& s : r.moments) {
        v.each(s.time, s.pinned);
        if (v.version >= 3) v(s.fronts);
        else s.fronts = Fronts::None;
        describe(v, s.state);
        if (v.version < 8) s.state.living = r.params.particleCount;
        describe(v, s.outcome);
        v.size(s.clumps, kMaxClumps);
        for (Clump& c : s.clumps) describe(v, c);
        s.analyzed = true;
        if (v.version >= 4) {
            v.each(s.watch.time, s.watch.least, s.watch.rising, s.watch.count);
            describe(v, s.watch.last);
        } else {
            s.watch = BlastWatch::guess(s.time, s.fronts == Fronts::None ? 1e30 : s.state.frontPower, r.blasts);
        }
    }
}

// At most `most` moments, evenly spread. The first and the last stay in any case, the marked ones if there is room.
bool thin(std::vector<Snapshot>& moments, size_t most) {
    for (const bool marked : {true, false})
        for (size_t stride = 1; stride <= moments.size(); ++stride) {
            auto stays = [&](size_t i) { return i % stride == 0 || (marked && moments[i].pinned) || i + 1 == moments.size(); };
            size_t count = 0;
            for (size_t i = 0; i < moments.size(); ++i) count += stays(i);
            if (count > most) continue;
            std::vector<Snapshot> kept;
            for (size_t i = 0; i < moments.size(); ++i)
                if (stays(i)) kept.push_back(std::move(moments[i]));
            moments = std::move(kept);
            return true;
        }
    return false;
}

class File {
public:
    File(const std::string& path, int flags) : handle(open(path.c_str(), flags | O_CLOEXEC, 0600)) {}
    ~File() { close(); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    bool close() {
        const bool ok = handle < 0 || ::close(handle) == 0;
        handle = -1;
        return ok;
    }
    bool write(const void* data, size_t bytes, uint64_t at) {
        for (const char* p = static_cast<const char*>(data); bytes;) {
            const ssize_t n = pwrite(handle, p, bytes, off_t(at));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            p += n;
            at += uint64_t(n);
            bytes -= size_t(n);
        }
        return true;
    }
    bool read(void* data, size_t bytes, uint64_t at) const {
        for (char* p = static_cast<char*>(data); bytes;) {
            const ssize_t n = pread(handle, p, bytes, off_t(at));
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            p += n;
            at += uint64_t(n);
            bytes -= size_t(n);
        }
        return true;
    }

    int handle;
};

bool full(int error) { return error == ENOSPC || error == EDQUOT || error == EFBIG; }

RunFile write(File& file, SavedRun& run, std::atomic<float>& progress, uint64_t most) {
    struct statvfs disk{};
    if (file.handle < 0 || fstatvfs(file.handle, &disk) != 0) return full(errno) ? RunFile::NoRoom : RunFile::Failed;
    Header h{};
    std::memcpy(h.magic, kMagic, sizeof kMagic);
    h.version = kVersion;
    h.particles = uint32_t(run.materials.size());
    h.words = snapshotWords(run.params.small());
    const size_t bytes = size_t(h.particles) * h.words * 4;
    h.blockBytes = aligned(bytes);
    const uint64_t room = std::min(most, uint64_t(disk.f_bavail) * disk.f_frsize / 2);
    if (!thin(run.moments, size_t(room / h.blockBytes))) return RunFile::NoRoom;
    h.moments = uint32_t(run.moments.size());

    Values v;
    describe(v, run);
    if (!v.ok) return RunFile::Failed;
    h.values = v.list.size();
    std::vector<char> info(v.list.size() * sizeof(double) + h.particles);
    std::memcpy(info.data(), v.list.data(), v.list.size() * sizeof(double));
    std::copy(run.materials.begin(), run.materials.end(), reinterpret_cast<uint8_t*>(info.data()) + v.list.size() * sizeof(double));
    h.checksum = checksum(info.data(), info.size());
    h.firstBlock = aligned(sizeof h + info.size());

    // Claimed in one go: that is quicker, and a phone without room is known at once.
    const uint64_t size = h.firstBlock + h.blockBytes * h.moments;
    if (fallocate(file.handle, 0, 0, off_t(size)) != 0 && (full(errno) || ftruncate(file.handle, off_t(size)) != 0))
        return full(errno) ? RunFile::NoRoom : RunFile::Failed;
    bool ok = file.write(&h, sizeof h, 0) && file.write(info.data(), info.size(), sizeof h);
    size_t unsynced = 0;
    for (size_t i = 0; ok && i < run.moments.size(); ++i) {
        ok = file.write(run.moments[i].words.get(), bytes, h.firstBlock + h.blockBytes * i);
        run.moments[i].words.reset();
        // Little by little, so the phone does not choke on gigabytes at the end and the progress is true.
        if (ok && ((unsynced += bytes) >= kSyncEvery || i + 1 == run.moments.size())) {
            ok = fdatasync(file.handle) == 0;
            unsynced = 0;
            progress = float(i + 1) / float(run.moments.size());
        }
    }
    ok = ok && fsync(file.handle) == 0;
    if (!ok) return full(errno) ? RunFile::NoRoom : RunFile::Failed;
    return file.close() ? RunFile::Ok : RunFile::Failed;
}

// How the middle of a scene moved: from where it was before and after, or as its bodies did while nearly all is in them.
void findDrift(std::vector<Snapshot>& moments) {
    const size_t n = moments.size();
    const auto pace = [&](size_t i) { return (moments[i + 1].outcome.middle - moments[i].outcome.middle) / (moments[i + 1].time - moments[i].time); };
    for (size_t i = 1; i + 1 < n; ++i) {
        const double before = moments[i].time - moments[i - 1].time, after = moments[i + 1].time - moments[i].time;
        moments[i].outcome.drift = (pace(i - 1) * after + pace(i) * before) / (before + after);
    }
    if (n > 1) {
        moments[0].outcome.drift = n > 2 ? pace(0) * 2.0 - moments[1].outcome.drift : pace(0);
        moments[n - 1].outcome.drift = n > 2 ? pace(n - 2) * 2.0 - moments[n - 2].outcome.drift : pace(0);
    }
    for (Snapshot& s : moments) {
        Outcome& o = s.outcome;
        Vec3d push;
        double mass = 0;
        for (const Clump& c : s.clumps)
            if (c.kind != ClumpKind::Hole) push += c.vel * c.mass, mass += c.mass;
        const double whole = o.wholePercent / std::max(100.0 - o.swallowedPercent, 1e-9);
        if (mass > 0) o.drift = lerp(o.drift, push / mass, double(smoothstep(0.9f, 1.0f, float(whole))));
    }
}

}  // namespace

RunFile writeRun(const std::string& path, SavedRun run, std::atomic<float>& progress, uint64_t most) {
    progress = 0;
    std::erase_if(run.moments, [](const Snapshot& s) { return !s.analyzed; });
    if (run.moments.empty() || run.materials.empty()) return RunFile::Failed;
    File file(path, O_CREAT | O_TRUNC | O_WRONLY);
    const RunFile result = write(file, run, progress, most);
    if (result != RunFile::Ok) {
        THEIA_LOGE("Saving a run failed (%d): %s", int(result), std::strerror(errno));
        unlink(path.c_str());
    }
    return result;
}

RunFile readRun(const std::string& path, SavedRun& run) {
    run = {};
    const File file(path, O_RDONLY);
    struct stat st{};
    Header h{};
    if (file.handle < 0 || fstat(file.handle, &st) != 0 || !file.read(&h, sizeof h, 0)) return RunFile::Unreadable;
    const uint64_t info = h.values * sizeof(double) + h.particles;
    if (std::memcmp(h.magic, kMagic, sizeof kMagic) != 0 || h.version < 1 || h.version > kVersion ||
        (h.words != snapshotWords(false) && h.words != snapshotWords(true)) ||
        h.particles < kMinParticles || h.particles > kMaxParticles || !h.moments || h.values > kMostInfo / sizeof(double) ||
        h.firstBlock != aligned(sizeof h + info) || h.blockBytes != aligned(uint64_t(h.particles) * h.words * 4) ||
        uint64_t(st.st_size) != h.firstBlock + h.blockBytes * h.moments) {
        THEIA_LOGE("%s is not a complete run of version 1 to %u", path.c_str(), kVersion);
        return RunFile::Unreadable;
    }
    std::vector<char> data(info);
    if (!file.read(data.data(), data.size(), sizeof h) || checksum(data.data(), data.size()) != h.checksum) {
        THEIA_LOGE("%s is damaged", path.c_str());
        return RunFile::Unreadable;
    }
    Values v;
    v.reading = true;
    v.version = h.version;
    v.list.resize(h.values);
    std::memcpy(v.list.data(), data.data(), h.values * sizeof(double));
    SavedRun r;
    r.moments.resize(h.moments);
    describe(v, r);
    if (!v.complete() || r.params.particleCount != h.particles || h.words != snapshotWords(r.params.small())) return RunFile::Unreadable;
    const auto* material = reinterpret_cast<const uint8_t*>(data.data()) + h.values * sizeof(double);
    r.materials.assign(material, material + h.particles);
    findDrift(r.moments);

    // Private: nothing that happens to the moments from here on reaches the file.
    const size_t size = size_t(st.st_size);
    void* map = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_NORESERVE, file.handle, 0);
    if (map == MAP_FAILED) return RunFile::Failed;
    const std::shared_ptr<char> all(static_cast<char*>(map), [size](char* p) { munmap(p, size); });
    for (size_t i = 0; i < r.moments.size(); ++i)
        r.moments[i].words = {all, reinterpret_cast<uint32_t*>(all.get() + h.firstBlock + h.blockBytes * i)};
    run = std::move(r);
    return RunFile::Ok;
}

}  // namespace theia

// The packed snapshot: GPU encoder against CPU decoder, and restarting from it.
#include <algorithm>

#include "core/snapshot.h"
#include "gpu.h"

using namespace theia;

namespace {

struct Taken {
    gpu::SimState state;
    std::vector<uint32_t> words, stress;
};

// Runs until the last cycle is the one that wrote a snapshot.
bool takeSnapshot(test::Sim& s, Taken& out) {
    vk::Device& dev = test::gpu().device;
    for (int i = 0; i < 400; ++i) {
        s.cycles(1);
        const gpu::SimState st = s.state();
        if (st.snapCount == 0) continue;
        const uint32_t slot = (st.snapCount - 1) % SNAPSHOT_SLOTS;
        dev.invalidate(s.sim.snapshotHeaders());
        dev.invalidate(s.sim.snapshotData());
        const gpu::SimState header = s.sim.snapshotHeaders().as<gpu::SimState>()[slot];
        dev.immediate([&](VkCommandBuffer cmd) { s.sim.recordSnapshotAck(cmd, st.snapCount); });
        if (header.step != st.step || st.step < 70) continue;
        const size_t words = size_t(s.sim.particles()) * SNAPSHOT_WORDS;
        const uint32_t* base = s.sim.snapshotData().as<uint32_t>() + slot * words;
        out = {header, std::vector<uint32_t>(base, base + words)};
        if (s.sim.settings().small) {
            dev.invalidate(s.sim.snapshotStress());
            const size_t more = size_t(s.sim.particles()) * STRESS_WORDS;
            const uint32_t* stress = s.sim.snapshotStress().as<uint32_t>() + slot * more;
            out.stress.assign(stress, stress + more);
        }
        return true;
    }
    return false;
}

// What the engine gives the solver to go on from a moment. `p`: any state of the run, for what is iron and whose it is.
ParticleState stateOf(const Taken& snap, const test::Particles& p, float particleMass) {
    ParticleFrame f;
    decodeSnapshot(snap.words, f);
    ParticleState state;
    const size_t n = f.size();
    state.posMass.resize(n);
    state.velU.resize(n);
    state.rho = f.rho;
    state.material.resize(n);
    state.stress = snap.stress;
    for (size_t i = 0; i < n; ++i) {
        state.posMass[i] = {f.pos[i].x, f.pos[i].y, f.pos[i].z, particleMass};
        state.velU[i] = {f.vel[i].x, f.vel[i].y, f.vel[i].z, f.u[i]};
    }
    for (size_t k = 0; k < n; ++k) {
        const uint32_t id = p.meta[k].id;
        state.material[id] = (p.meta[k].bits & 3u) | (snap.words[id * SNAPSHOT_WORDS + 4] & 0xFFFF0000u);
    }
    return state;
}

bool halfClose(float decoded, float live) { return std::abs(decoded - live) <= std::abs(live) / 1500.0f + 1.0e-7f; }

}  // namespace

TEST("snapshot/decoded data matches the live buffers") {
    test::Sim s(test::Sim::defaults(4096), 0.05);
    s.start(2);
    Taken snap;
    CHECK(takeSnapshot(s, snap));
    if (snap.words.empty()) return;
    const test::Particles p = s.particles();
    ParticleFrame f;
    decodeSnapshot(snap.words, f);
    CHECK(f.size() == p.pos.size());
    double worstPos = 0;
    int badVel = 0, badState = 0, noted = 0;
    for (size_t k = 0; k < p.pos.size(); ++k) {
        const size_t i = p.meta[k].id;
        const float live[3] = {p.pos[k].x, p.pos[k].y, p.pos[k].z};
        const float got[3] = {f.pos[i].x, f.pos[i].y, f.pos[i].z};
        for (int c = 0; c < 3; ++c)
            worstPos = std::max(worstPos, std::abs(double(got[c]) - live[c]) / std::sqrt(4.0 + double(live[c]) * live[c]));
        badVel += !halfClose(f.vel[i].x, p.vel[k].x) + !halfClose(f.vel[i].y, p.vel[k].y) +
                  !halfClose(f.vel[i].z, p.vel[k].z);
        badState += !halfClose(f.u[i], p.vel[k].w) + !halfClose(f.rho[i], p.thermo[k].x);
        const uint32_t front = snap.words[i * SNAPSHOT_WORDS + 4] >> 16;
        badState += front != p.meta[k].bits >> 16;
        noted += front != 0;
    }
    std::printf("    worst position error %.2e (scaled)\n", worstPos);
    CHECK_LT(worstPos, 1e-5);
    CHECK(badVel == 0);
    CHECK(badState == 0);
    CHECK(noted > 100);  // the shock of the impact is under way

    std::vector<uint8_t> membership(f.size());
    for (size_t i = 0; i < membership.size(); ++i) membership[i] = uint8_t(i % 17);
    std::vector<uint32_t> words = snap.words;
    writeMembership(words, membership);
    int wrong = 0;
    for (size_t i = 0; i < membership.size(); ++i) {
        const size_t o = i * SNAPSHOT_WORDS;
        wrong += (words[o + 5] >> 24) != membership[i] || (words[o + 5] & 0xFFFFFFu) != (snap.words[o + 5] & 0xFFFFFFu);
        wrong += std::memcmp(&words[o], &snap.words[o], 20) != 0;
    }
    CHECK(wrong == 0);
    CHECK_VALIDATION();
}

TEST("snapshot/the ring stops when unread and resumes on acknowledge") {
    test::Sim s(test::Sim::defaults(2048), 1e-4);  // a snapshot wanted every cycle
    s.start(0);
    s.cycles(20);
    CHECK(s.state().snapCount - s.state().snapAck == SNAPSHOT_SLOTS);
    const uint32_t count = s.state().snapCount;
    test::gpu().device.immediate([&](VkCommandBuffer cmd) { s.sim.recordSnapshotAck(cmd, count); });
    s.cycles(3);
    CHECK(s.state().snapCount == count + 3);
    CHECK_VALIDATION();
}

TEST("snapshot/restore keeps total energy and stays stable") {
    test::Sim s(test::Sim::defaults(4096), 0.05);
    s.start(2);
    Taken snap;
    CHECK(takeSnapshot(s, snap));
    if (snap.words.empty()) return;
    const ParticleState state = stateOf(snap, s.particles(), s.sim.config().particleMass);
    const size_t n = state.rho.size();

    test::Sim r(test::Sim::defaults(4096), 0.05);
    test::gpu().device.immediate([&](VkCommandBuffer cmd) {
        r.sim.recordRestore(cmd, r.upload, state, snap.state, test::simTime(snap.state) + 0.05);
    });
    r.cycles(1);  // force evaluation, dt = 0
    const gpu::SimState a = r.state();
    const double e0 = test::totalEnergy(snap.state);
    const double error = std::abs(test::totalEnergy(a) - e0) / std::abs(e0);
    CHECK_NEAR(test::simTime(a), test::simTime(snap.state), 1e-6);
    CHECK(a.step == snap.state.step);
    CHECK_LT(error, 1e-3);
    auto forgotten = [&](double after) {  // shock fronts that went through before the snapshot
        const test::Particles q = r.particles();
        int wrong = 0;
        for (size_t k = 0; k < n; ++k) {
            const uint32_t was = state.material[q.meta[k].id] >> 16, is = q.meta[k].bits >> 16;
            if (after == 0) wrong += is != was;
            else if (was) wrong += is == 0;
        }
        return wrong;
    };
    CHECK(forgotten(0) == 0);
    double worst = 0;
    for (int i = 0; i < 25; ++i) {
        r.cycles(1);
        worst = std::max(worst, std::abs(test::totalEnergy(r.state()) - e0) / std::abs(e0));
    }
    std::printf("    restore energy error %.4f%%, worst over 100 more steps %.4f%%\n", 100 * error, 100 * worst);
    CHECK_LT(worst, 2e-3);
    CHECK(test::simTime(r.state()) > test::simTime(snap.state));
    CHECK(forgotten(test::simTime(r.state()) - test::simTime(snap.state)) == 0);
    CHECK_VALIDATION();
}

// The gas of a star slows a planet down step by step, by a share that was found in the step before. A run goes on with a step
// that has no length and only finds out what acts: in that one nothing may slow down.
TEST("snapshot/a planet inside a star goes on as fast as it was recorded") {
    vk::Device& dev = test::gpu().device;
    ImpactParams p;
    p.particleCount = 2048;
    p.bodies = {{BodyType::Star, 1.0f}, {BodyType::Planet, 8.0f, 0.3f, {5, 0, 0}, {}}};
    ScenarioBuilder builder;
    const Staging staged = builder.stage(p);
    std::vector<ParticleInit> init;
    builder.particles(init);
    const BodyState& planet = *staged.points().front();
    gpu::SimState at{};
    at.living = p.particleCount;
    at.hole[0] = {0.5f, 0.1f, 0, float(planet.mass), -2, 0, 0};  // no scene begins with one in the other
    at.hole[0].reach = float(planet.reach);
    at.hole[0].feeding = 4e-4f;  // each particle weighs twenty times as much as the planet, and some fifty are near it

    SimSettings settings;
    settings.particles = p.particleCount;
    settings.totalMass = staged.mass;
    settings.stars = true;
    settings.holes = {at.hole[0]};
    GpuSim sim(dev, *test::gpu().sort);
    sim.configure(settings);
    ParticleState state;
    for (const ParticleInit& i : init) {
        state.posMass.push_back({i.pos.x, i.pos.y, i.pos.z, sim.config().particleMass});
        state.velU.push_back({0, 0, 0, i.u});
        state.rho.push_back(i.rho);
        state.material.push_back(i.material);
    }
    vk::Buffer upload = dev.createBuffer(sim.stagingBytes(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Upload);
    dev.immediate([&](VkCommandBuffer cmd) { sim.recordRestore(cmd, upload, state, at, 1e9); });
    float left[2], gas[2];  // how fast the planet and the fastest gas are, after the step without length and after the first true one
    for (int k = 0; k < 2; ++k) {
        dev.immediate([&](VkCommandBuffer cmd) { sim.recordFullCycle(cmd); });
        const gpu::SimState now = test::download<gpu::SimState>(sim.stateBuffer(), 1)[0];
        left[k] = -now.hole[0].vx;
        gas[k] = 0;
        for (const Vec4f& v : test::download<Vec4f>(*sim.arrays().vel, p.particleCount)) gas[k] = std::max(gas[k], -v.x);
        std::printf("    after %u steps, at %.5f: planet %.4f of 2, gas %.6f at most, share %.6f\n", now.step, test::simTime(now), left[k], gas[k], now.hole[0].feeding);
        CHECK(now.step == 4u * uint32_t(k) && now.hole[0].mass == at.hole[0].mass);
    }
    dev.destroy(upload);
    CHECK_NEAR(left[0], 2, 1e-4);
    CHECK(gas[0] == 0);
    CHECK(left[1] < 1.8f && left[1] > 0 && gas[1] > 0);
    CHECK_VALIDATION();
}

// Rock that bears its own weight is under stress all the time. A run that goes on without it would first give way.
TEST("snapshot/a run of small worlds goes on under the stress it was recorded with") {
    ImpactParams crash = test::Sim::defaults(4096);
    crash.totalMass = kSmallMass;
    crash.velocity = 1.0f;
    crash.massRatio = 0.2f;
    test::Sim s(crash, 0.05);
    s.start(6);
    while (test::simTime(s.state()) < s.staging.approach.contactTime + units::fromHours(0.25)) s.cycles(4);
    Taken snap;
    CHECK(takeSnapshot(s, snap));
    if (snap.words.empty()) return;
    const size_t n = s.sim.particles();
    const test::Particles p = s.particles();

    // As the solver keeps it, see sim_hydro.glsl: what neighbors see first, then two rows for each particle.
    const std::vector<Vec4f> rows = test::download<Vec4f>(*s.sim.arrays().stress, 3 * (n + 1));
    double worst = 0;
    int under = 0;
    for (size_t k = 0; k < n; ++k) {
        const Vec4f &a = rows[n + 1 + 2 * k], &b = rows[n + 2 + 2 * k];
        const float live[] = {a.x, a.y, a.z, a.w, b.x, b.y};
        const uint32_t* w = &snap.stress[p.meta[k].id * STRESS_WORDS];
        const std::array<float, 6> got = decodeStress(w[0], w[1]);
        double most = 0, off = 0;
        for (int c = 0; c < 6; ++c) {
            most = std::max(most, double(std::abs(live[c])));
            off = std::max(off, double(std::abs(got[c] - live[c])));
        }
        under += most > 0;
        if (off > 0) worst = std::max(worst, off / std::max(most, 1e-20));
    }
    std::printf("    %d of %zu particles under stress, recorded to %.2f %%\n", under, n, 100 * worst);
    CHECK(under > 1000);
    CHECK_LT(worst, 0.004);

    // One goes on with it and one without, beside the run that never stopped.
    test::Sim with(crash, 0.05), without(crash, 0.05);
    ParticleState state = stateOf(snap, p, s.sim.config().particleMass);
    for (test::Sim* r : {&with, &without}) {
        test::gpu().device.immediate([&](VkCommandBuffer cmd) {
            r->sim.recordRestore(cmd, r->upload, state, snap.state, test::simTime(snap.state) + 0.05);
        });
        r->cycles(1);  // force evaluation, dt = 0
        state.stress.clear();
    }
    auto speeds = [n](const test::Sim& of) {
        const test::Particles q = of.particles();
        std::vector<Vec4f> v(n);
        for (size_t k = 0; k < n; ++k) v[q.meta[k].id] = q.vel[k];
        return v;
    };
    for (int k = 0; k < 4; ++k) {
        for (test::Sim* r : {&s, &with, &without}) r->cycles(5);
        const std::vector<Vec4f> never = speeds(s);
        auto apart = [&](const test::Sim& r) {
            const std::vector<Vec4f> v = speeds(r);
            double sum = 0;
            for (size_t i = 0; i < n; ++i) {
                const double x = v[i].x - never[i].x, y = v[i].y - never[i].y, z = v[i].z - never[i].z;
                sum += x * x + y * y + z * z;
            }
            return std::sqrt(sum / double(n));
        };
        const double a = apart(with), b = apart(without);
        std::printf("    %.2f h later speeds are off by %.1e, without the stress by %.1e\n",
                    units::hours(test::simTime(s.state()) - test::simTime(snap.state)), a, b);
        CHECK_LT(a, 0.2 * b);
    }
    CHECK_VALIDATION();
}

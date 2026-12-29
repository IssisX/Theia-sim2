// The GPU solver against brute force, conservation through a giant impact, and determinism.
#include <algorithm>
#include <array>
#include <random>

#include "core/materials.h"
#include "core/units.h"
#include "gpu.h"

using namespace theia;

namespace {

void compareForces(const test::Sim& s, const test::Particles& p, const char* when) {
    const size_t n = p.pos.size();
    const double eps2 = s.sim.config().eps2;
    double worstDensity = 0;
    std::vector<double> gravity(n);
    double potential = 0, directPotential = 0;
    for (size_t i = 0; i < n; ++i) {
        const Vec3d xi{p.pos[i].x, p.pos[i].y, p.pos[i].z};
        const double h = p.pred[i].w;
        double rho = 0, phi = 0;
        Vec3d a{};
        for (size_t j = 0; j < n; ++j) {
            const Vec3d d = xi - Vec3d{p.pos[j].x, p.pos[j].y, p.pos[j].z};
            const double r2 = dot(d, d), m = p.pos[j].w;
            if (r2 < 4 * h * h) {
                const double q = std::sqrt(r2) / h, w = 1 - 0.5 * q;
                rho += m * w * w * w * w * (2 * q + 1);
            }
            if (j != i) {
                const double ir = 1.0 / std::sqrt(r2 + eps2);
                phi -= m * ir;
                a -= d * (m * ir * ir * ir);
            }
        }
        rho *= 21.0 / (16.0 * kPi * h * h * h);
        worstDensity = std::max(worstDensity, std::abs(p.thermo[i].x / rho - 1.0));
        const Vec3d tree{p.grav[i].x, p.grav[i].y, p.grav[i].z};
        gravity[i] = length(tree - a) / std::max(length(a), 1e-12);
        potential += 0.5 * p.pos[i].w * p.grav[i].w;
        directPotential += 0.5 * p.pos[i].w * phi;
    }
    // The pressure and viscosity forces are pairwise antisymmetric, so they sum to zero. (Tree
    // gravity is not, which is where the little net momentum comes from.)
    Vec3d net{};
    double magnitude = 0;
    for (size_t i = 0; i < n; ++i) {
        const Vec3d f = Vec3d{p.acc[i].x, p.acc[i].y, p.acc[i].z} * double(p.pos[i].w);
        net += f;
        magnitude += length(f);
    }
    std::printf("    %s: net hydro force %.2e of the summed magnitudes\n", when, length(net) / magnitude);
    CHECK_LT(length(net) / magnitude, 1e-5);
    std::sort(gravity.begin(), gravity.end());
    const double median = gravity[n / 2], p99 = gravity[n * 99 / 100];
    std::printf("    %s: density worst %.2e; gravity median %.3f%% p99 %.3f%%; potential error %.2e\n", when,
                worstDensity, 100 * median, 100 * p99, std::abs(potential / directPotential - 1));
    CHECK_LT(worstDensity, 1e-3);
    CHECK_LT(median, 0.004);
    CHECK_LT(p99, 0.02);
    CHECK_LT(std::abs(potential / directPotential - 1), 2e-3);
}

bool finite(const std::vector<Vec4f>& v) {
    return std::all_of(v.begin(), v.end(), [](const Vec4f& a) {
        return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z) && std::isfinite(a.w);
    });
}

template <class T> bool sameBytes(const std::vector<T>& a, const std::vector<T>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0;
}

void checkSame(const test::Particles& a, const test::Particles& b) {
    CHECK(sameBytes(a.pos, b.pos));
    CHECK(sameBytes(a.vel, b.vel));
    CHECK(sameBytes(a.pred, b.pred));
    CHECK(sameBytes(a.thermo, b.thermo));
    CHECK(sameBytes(a.meta, b.meta));
}

}  // namespace

// One impact serves both the force comparison and the conservation budget. It takes this many particles
// for some lists to run over once matter has spread out, which must cost time and nothing else.
TEST("solver/conservation and brute force through a 45 degree impact") {
    for (const test::Way way : {test::kUsual, test::kShockEngine, test::kMeasuredRock}) {
        std::printf("    %s\n", way.name());
        test::Sim s(test::Sim::defaults(8192, way));
        s.start(6);
        s.cycles(1);
        const gpu::SimState first = s.state();
        const double e0 = test::totalEnergy(first);
        const Vec3d l0{first.angX, first.angY, first.angZ};
        const double impactorMomentum = s.staging.impactor.mass * length(s.staging.impactor.vel);
        compareForces(s, s.particles(), "at launch");

        const double contact = s.staging.approach.contactTime;
        const double end = contact + units::fromHours(1.5);
        double worstE = 0, worstL = 0, worstP = 0, peakDensity = 0, minDt = 1e9;
        int cycles = 0, pinned = 0, pinnedRun = 0, longestPinned = 0;
        bool compared = false;
        gpu::SimState st = first;
        vk::Device& dev = test::gpu().device;
        vk::Buffer readback =
            dev.createBuffer(sizeof st, VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Readback);
        while (test::simTime(st) < end && cycles < 1000) {
            dev.immediate([&](VkCommandBuffer cmd) {
                s.sim.recordFullCycle(cmd);
                vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
                const VkBufferCopy region{0, 0, sizeof st};
                vkCmdCopyBuffer(cmd, s.sim.stateBuffer().handle, readback.handle, 1, &region);
            });
            dev.invalidate(readback);
            st = *readback.as<gpu::SimState>();
            ++cycles;
            minDt = std::min(minDt, double(st.dt));
            const bool atMin = st.dt <= 1.01f * s.sim.config().dtMin;
            pinned += atMin;
            pinnedRun = atMin ? pinnedRun + 1 : 0;
            longestPinned = std::max(longestPinned, pinnedRun);
            const double e = test::totalEnergy(st);
            worstE = std::max(worstE, std::abs(e - e0) / std::abs(e0));
            worstL = std::max(worstL, length(Vec3d{st.angX, st.angY, st.angZ} - l0) / length(l0));
            worstP = std::max(worstP, length(Vec3d{st.momX, st.momY, st.momZ}) / impactorMomentum);
            peakDensity = std::max(peakDensity, double(st.peakDensity));
            if (!std::isfinite(e) || !std::isfinite(st.dt)) break;
            if (!compared && test::simTime(st) > contact + 0.6) {
                compareForces(s, s.particles(), "during impact");
                compared = true;
            }
        }
        dev.destroy(readback);
        const test::Particles p = s.particles();
        std::printf("    %d cycles to t=%.2f (contact %.2f), min dt %.4f, at dtMin %d\n", cycles, test::simTime(st), contact,
                    minDt, pinned);
        std::printf("    drift: energy %.4f%%, angular momentum %.4f%%, momentum %.2e of the impactor's\n", 100 * worstE,
                    100 * worstL, worstP);
        std::printf("    E0=%.5f radiated=%.5f internal %.5f -> %.5f, peak density %.0f kg/m3\n", e0,
                    double(st.radiated), double(first.internal), double(st.internal),
                    peakDensity * units::kDensityKgM3);
        CHECK(test::simTime(st) >= end);
        CHECK(compared);
        compareForces(s, p, "after impact");
        CHECK(st.internal > first.internal);  // the impact really happened
        CHECK_LT(worstE, 0.002);
        CHECK_LT(worstL, 0.005);
        CHECK_LT(worstP, 5e-3);
        CHECK_LT(longestPinned, 5);
        CHECK(finite(p.pos) && finite(p.vel) && finite(p.thermo));
        int crushed = 0;
        for (size_t i = 0; i < p.pos.size(); ++i)
            crushed += p.thermo[i].x > 4.0f * materials().mat[p.meta[i].bits & 1u].rho0;
        CHECK(crushed == 0);
        CHECK_LT(peakDensity, 4.0 * materials().mat[kIron].rho0);
        CHECK_VALIDATION();
    }
}

TEST("solver/particles note the shock front when it comes through, one after the other") {
    test::Sim s(test::Sim::defaults(16384));
    s.start(15);
    const double contact = s.staging.approach.contactTime;
    while (test::simTime(s.state()) < contact - 0.5) s.cycles(2);
    const double before = s.state().frontPower;
    double peak = 0;
    int early = 0;
    for (const test::Meta& m : s.particles().meta) early += test::notedFront(m.bits).any && test::notedFront(m.bits).energy > -11;
    std::printf("    noted before the contact: %d\n", early);
    for (gpu::SimState st = s.state(); test::simTime(st) < contact + 0.5; st = s.state()) {
        s.cycles(2);
        peak = std::max(peak, double(st.frontPower));
    }
    std::printf("    power in fronts: %.2e before the contact, %.2e at its peak\n", before, peak);
    CHECK(early < 20);
    CHECK_LT(before, 0.01 * peak);

    // Deep in Earth it comes through later and later, away from where Theia hit, and neighbors agree on when.
    const test::Particles p = s.particles();
    const double now = test::simTime(s.state());
    auto place = [&](size_t i) { return Vec3d{p.pos[i].x, p.pos[i].y, p.pos[i].z}; };
    Vec3d center{}, first{};
    double iron = 0, firsts = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, syy = 0;
    for (size_t i = 0; i < p.meta.size(); ++i)
        if ((p.meta[i].bits & 3u) == 1u) center += place(i), ++iron;
    center = center / iron;
    std::vector<Vec3d> at;
    std::vector<double> when, apart;
    for (size_t i = 0; i < p.meta.size(); ++i)
        if (const test::NotedFront f = test::notedFront(p.meta[i].bits);
            !(p.meta[i].bits & 2u) && length(place(i) - center) < 0.6 && f.any && f.energy > -10) {
            at.push_back(place(i));
            when.push_back(now - f.age);
        }
    const double n = double(at.size());
    CHECK(n > 500);
    if (n < 500) return;
    std::vector<double> sorted = when;
    std::sort(sorted.begin(), sorted.end());
    for (size_t i = 0; i < at.size(); ++i)
        if (when[i] <= sorted[at.size() / 20]) first += at[i], ++firsts;
    first = first / firsts;
    for (size_t i = 0; i < at.size(); ++i) {
        const double d = length(at[i] - first), t = when[i];
        sx += d; sy += t; sxx += d * d; sxy += d * t; syy += t * t;
        size_t near = i ? 0 : 1;
        for (size_t k = 0; k < at.size(); ++k)
            if (k != i && length(at[k] - at[i]) < length(at[near] - at[i])) near = k;
        apart.push_back(std::abs(when[near] - t));
    }
    std::nth_element(apart.begin(), apart.begin() + ptrdiff_t(apart.size() / 2), apart.end());
    const double speed = (n * sxx - sx * sx) / (n * sxy - sx * sy);
    const double together = (n * sxy - sx * sy) / std::sqrt((n * sxx - sx * sx) * (n * syy - sy * sy));
    std::printf("    %.0f particles: speed of the front %.2f, correlation of way and time %.3f, neighbors %.4f apart\n", n, speed, together,
                apart[apart.size() / 2]);
    CHECK(together > 0.85);
    CHECK(speed > 1.0 && speed < 3.0);
    CHECK_LT(apart[apart.size() / 2], 0.03);

    // Two units of time later hardly anyone has forgotten it, unless another one came through.
    std::vector<uint8_t> struck(p.meta.size());
    for (const test::Meta& m : p.meta) struck[m.id] = test::notedFront(m.bits).any;
    while (test::simTime(s.state()) < now + 2) s.cycles(2);
    double all = 0, still = 0;
    for (const test::Meta& m : s.particles().meta)
        if (struck[m.id]) all += 1, still += test::notedFront(m.bits).any;
    std::printf("    %.1f %% of %.0f still note a front after two more units of time\n", 100 * still / all, all);
    CHECK(still > 0.999 * all);
    CHECK_VALIDATION();
}

TEST("solver/the shock engine makes thinner fronts of the same crash") {
    // Head on, so that a front runs along one line into each planet. The steeper the speed changes there, the thinner it is.
    double steepest[2] = {};
    for (const bool shockEngine : {false, true}) {
        ImpactParams params = test::Sim::defaults(16384, {shockEngine});
        params.angleDeg = 0;
        params.velocity = 1.3f;
        params.massRatio = 0.45f;
        params.coreFraction = 0.1f;
        test::Sim s(params);
        s.start(10);
        const double contact = s.staging.approach.contactTime;
        int looks = 0;
        while (test::simTime(s.state()) < contact + 0.15) s.cycles(1);
        for (; test::simTime(s.state()) < contact + 0.45; s.cycles(1), ++looks) {
            const test::Particles p = s.particles();
            Vec3d axis{};
            for (size_t i = 0; i < p.vel.size(); ++i) {
                const Vec3d v{p.vel[i].x, p.vel[i].y, p.vel[i].z};
                axis += v * (dot(v, axis) < 0 ? -1.0 : 1.0);
            }
            axis = normalize(axis);
            constexpr double kBin = 0.08, kFrom = -1.6;
            std::array<double, 40> count{}, speed{};
            for (size_t i = 0; i < p.pos.size(); ++i) {
                const Vec3d x{p.pos[i].x, p.pos[i].y, p.pos[i].z}, v{p.vel[i].x, p.vel[i].y, p.vel[i].z};
                const double along = dot(x, axis), bin = (along - kFrom) / kBin;
                if (length(x - axis * along) > 0.5 || bin < 0 || bin >= double(count.size())) continue;
                ++count[size_t(bin)];
                speed[size_t(bin)] += dot(v, axis);
            }
            double steep[2] = {};  // on either side of the middle
            for (size_t k = 1; k < count.size(); ++k)
                if (count[k] >= 8 && count[k - 1] >= 8) {
                    double& most = steep[k > count.size() / 2];
                    most = std::max(most, std::abs(speed[k] / count[k] - speed[k - 1] / count[k - 1]) / kBin);
                }
            steepest[shockEngine] += (steep[0] + steep[1]) / 2;
        }
        CHECK(looks >= 3);
        steepest[shockEngine] /= looks;
    }
    std::printf("    speed changes by %.2f per Earth radius in a front, with the shock engine by %.2f\n", steepest[0], steepest[1]);
    CHECK(steepest[1] > 1.15 * steepest[0]);
    CHECK_VALIDATION();
}

// Planets that shrink everywhere at once: an approach without any jump. The shock engine does not brake it, but a step
// must still be short enough for it.
TEST("solver/a step follows the approach that the shock engine leaves alone") {
    test::Sim s(test::Sim::defaults(4096, test::kShockEngine));
    s.start(6);
    const test::Particles from = s.particles();
    const size_t n = from.pos.size();
    ParticleState state;
    state.posMass = from.pos;
    for (size_t i = 0; i < n; ++i) {
        const Vec3d& c = (from.meta[i].bits & 2u) ? s.staging.impactor.pos : s.staging.target.pos;
        const Vec4f& p = from.pos[i];
        constexpr float kRate = -16.0f;
        state.velU.push_back({kRate * (p.x - float(c.x)), kRate * (p.y - float(c.y)), kRate * (p.z - float(c.z)), from.vel[i].w});
        state.rho.push_back(from.thermo[i].x);
        state.material.push_back(from.meta[i].bits & 3u);
    }
    test::gpu().device.immediate([&](VkCommandBuffer cmd) { s.sim.recordRestore(cmd, s.upload, state, {}, 1e9); });
    s.cycles(2);  // the first finds out how the speed changes, the second goes by it

    const test::Particles p = s.particles();
    const gpu::SimState st = s.state();
    double limit = 1e9, withoutApproach = 1e9;
    for (size_t i = 0; i < n; ++i) {
        const double hi = p.pred[i].w;
        for (size_t j = 0; j < n; ++j) {
            const Vec3d d{double(p.pos[i].x) - p.pos[j].x, double(p.pos[i].y) - p.pos[j].y, double(p.pos[i].z) - p.pos[j].z};
            const double distance = length(d);
            if (i == j || distance >= 1.99 * std::max(hi, double(p.pred[j].w))) continue;
            const Vec3d v{double(p.pred[i].x) - p.pred[j].x, double(p.pred[i].y) - p.pred[j].y, double(p.pred[i].z) - p.pred[j].z};
            const double sound = std::abs(p.thermo[i].z) + std::abs(p.thermo[j].z), closing = std::max(-dot(v, d) / distance, 0.0);
            limit = std::min(limit, s.sim.config().cfl * 2.0 * hi / (sound + closing));
            withoutApproach = std::min(withoutApproach, s.sim.config().cfl * 2.0 * hi / sound);
        }
    }
    std::printf("    step %.5f, limit %.5f, by sound alone %.5f\n", st.dt, limit, withoutApproach);
    CHECK_LT(limit, 0.85 * withoutApproach);
    CHECK_LT(st.dt, 1.02 * limit);
    CHECK_VALIDATION();
}

// The state says what has really calculated the run, whenever the switch is touched.
TEST("solver/another engine begins with the next cycle, and every moment knows which ones it had") {
    test::Sim s(test::Sim::defaults(3 * GpuSim::kGrain));
    s.start(1);
    CHECK(s.state().engines == 0);
    s.cycles(2);
    CHECK(s.state().engines == ENGINE_USUAL);
    s.sim.useShockEngine(true);  // between two cycles: at once
    s.cycles(1);
    CHECK(s.state().engines == (ENGINE_USUAL | ENGINE_SHOCK));

    s.start(1);
    int passes = 0;
    auto stopHalfway = [&](const GpuSim::Slice& w) { return passes++ < 6 ? w.count : 0u; };
    test::gpu().device.immediate([&](VkCommandBuffer cmd) { CHECK(!s.sim.recordCycle(cmd, stopHalfway)); });
    s.sim.useShockEngine(false);  // in the middle of one: that one ends as it began
    s.cycles(1);
    CHECK(s.state().engines == ENGINE_SHOCK);
    s.cycles(1);
    CHECK(s.state().engines == (ENGINE_USUAL | ENGINE_SHOCK));
    CHECK_VALIDATION();
}

TEST("solver/the places of the heating and of the shock fronts are told apart") {
    test::Sim s(test::Sim::defaults(8192));
    s.start(6);
    const double contact = s.staging.approach.contactTime;
    double farthest = 0;
    for (const double after : {0.1, 0.3, 0.8}) {
        while (test::simTime(s.state()) < contact + after) s.cycles(1);
        const gpu::SimState st = s.state();
        const test::Particles p = s.particles();
        Vec3d heated{}, squeezed{};
        double heat = 0, front = 0;
        for (size_t i = 0; i < p.pos.size(); ++i) {
            const Vec3d x{p.pos[i].x, p.pos[i].y, p.pos[i].z};
            const double m = p.pos[i].w, rho = p.thermo[i].x, h = std::max(double(p.aux[i].w), 0.0) * m;
            // As in sim_squeeze.glsl.
            const double squeeze = std::max(-double(p.aux[i].z), 0.0), pressure = std::max(double(p.thermo[i].y), 0.0) * rho * rho;
            const double t = std::clamp((pressure - 0.005) / 0.010, 0.0, 1.0);
            const double f = m * squeeze * std::min(p.pred[i].w * std::abs(double(p.thermo[i].z)) * squeeze, pressure / rho) * t * t * (3 - 2 * t);
            heated += x * h;
            squeezed += x * f;
            heat += h;
            front += f;
        }
        heated = heated / heat;
        squeezed = squeezed / front;
        CHECK_NEAR(st.shockPower, heat, 1e-3 * heat);
        CHECK_NEAR(st.frontPower, front, 1e-3 * front);
        CHECK_LT(length(Vec3d{st.shockX, st.shockY, st.shockZ} - heated), 1e-3);
        CHECK_LT(length(Vec3d{st.frontX, st.frontY, st.frontZ} - squeezed), 1e-3);
        farthest = std::max(farthest, length(heated - squeezed));
    }
    std::printf("    up to %.2f Earth radii apart\n", farthest);
    CHECK(farthest > 0.05);
    CHECK_VALIDATION();
}

TEST("solver/same seed gives the same bits") {
    for (const test::Way way : {test::kUsual, test::kShockEngine, test::kBoth}) {
        test::Particles runs[2];
        for (test::Particles& r : runs) {
            test::Sim s(test::Sim::defaults(4096, way));
            s.start(2);
            s.cycles(60);  // well past first contact, many re-sorts
            CHECK(test::simTime(s.state()) > s.staging.approach.contactTime);
            r = s.particles();
        }
        checkSame(runs[0], runs[1]);
    }
    CHECK_VALIDATION();
}

TEST("solver/sliced cycles give the same bits as full cycles") {
    for (const test::Way way : {test::kUsual, test::kBoth}) {
        std::printf("    %s\n", way.name());
        // Several slices to a pass, so a cycle can stop inside one, and an odd rest at its end.
        constexpr int kCycles = 5;
        constexpr uint32_t kParticles = 3 * GpuSim::kGrain + 77;
        test::Sim whole(test::Sim::defaults(kParticles, way)), sliced(test::Sim::defaults(kParticles, way));
        whole.start(1);
        sliced.start(1);
        whole.cycles(kCycles);
        Prng rng(99);
        int done = 0, submissions = 0, stops = 0, cuts = 0, midCycle = 0;
        while (done < kCycles && submissions < 2000) {
            test::gpu().device.immediate([&](VkCommandBuffer cmd) {
                const bool complete = sliced.sim.recordCycle(
                    cmd,
                    [&](const GpuSim::Slice& s) -> uint32_t {
                        const double luck = rng.uniform();
                        stops += luck < 0.2;
                        cuts += luck >= 0.2 && luck < 0.7;
                        return luck < 0.2 ? 0 : luck < 0.7 ? uint32_t(rng.uniform() * s.count) : s.count;
                    });
                if (complete) sliced.sim.recordHandover(cmd);
                done += complete;
            });
            midCycle += sliced.sim.cycleInProgress();
            ++submissions;
        }
        std::printf("    %d submissions, %d stops, %d cuts, %d left a cycle in progress\n", submissions, stops, cuts, midCycle);
        CHECK(done == kCycles);
        CHECK(midCycle > kCycles);
        checkSame(whole.particles(), sliced.particles());
        CHECK(whole.state().step == sliced.state().step);
        CHECK_VALIDATION();
    }
}

// The picture shows new planets before the solver has looked at them.
TEST("solver/new planets come with what the solver is going to find") {
    for (const test::Way way : {test::kUsual, test::kMeasuredRock}) {
        test::Sim s(test::Sim::defaults(50000, way));
        s.place();
        const test::Particles told = s.particles();
        s.cycles(1);  // of length zero: it only looks
        const test::Particles found = s.particles();
        const size_t n = told.meta.size();
        std::vector<size_t> at(n);
        for (size_t i = 0; i < n; ++i) at[found.meta[i].id] = i;
        struct Off {
            std::vector<double> density, heat, surface;
            double phases = 0;
        } off[2];
        size_t moved = 0;
        for (size_t i = 0; i < n; ++i) {
            const size_t k = at[told.meta[i].id];
            const Vec4f a = told.surf[i], b = found.surf[k];
            Off& o = off[told.meta[i].bits & 1u];
            o.density.push_back(std::abs(told.thermo[i].x / found.thermo[k].x - 1));
            o.heat.push_back(std::abs(told.aux[i].y / found.aux[k].y - 1));
            o.surface.push_back(length(Vec3f{a.x - b.x, a.y - b.y, a.z - b.z}));
            o.phases += told.meta[i].bits != found.meta[k].bits;
            moved += std::memcmp(&told.pos[i], &found.pos[k], sizeof(Vec4f)) != 0;
        }
        CHECK(moved == 0);
        for (Off& o : off) {
            auto most = [](std::vector<double>& v) {
                std::sort(v.begin(), v.end());
                return v[v.size() * 99 / 100];
            };
            const double density = most(o.density), heat = most(o.heat), surface = most(o.surface);
            o.phases /= double(o.density.size());
            std::printf("    %s: 99 of 100 are off by less than %.1f %% in density, %.1f %% in temperature and %.3f in surface; "
                        "%.2f %% have another phase\n",
                        &o == off ? "rock" : "iron", 100 * density, 100 * heat, surface, 100 * o.phases);
            CHECK_LT(density, 0.03);
            CHECK_LT(heat, 0.15);
            CHECK_LT(surface, 0.06);
            CHECK_LT(o.phases, 0.015);
        }
        CHECK_VALIDATION();
    }
}

// At START a planet must already have the shape its spin gives it, or it would swing and shed matter before the impact.
TEST("solver/a planet at the highest spin keeps its shape, spin and energy") {
    for (const test::Way way : {test::kUsual, test::kShockEngine, test::kMeasuredRock}) {
        std::printf("    %s\n", way.name());
        ImpactParams p = test::Sim::defaults(8192, way);
        p.targetSpin = kMostSpin;
        p.impactorSpin = -kMostSpin;
        p.coolingBoost = 0;
        p.custom = true;  // so far apart that each is alone
        p.customPos = {60, 0, 0};
        test::Sim s(p);
        struct Shape {
            double equator = 0, pole = 0, spin = 0, far = 0;
        };
        auto shapes = [&] {
            const test::Particles q = s.particles();
            std::array<Shape, 2> out;
            for (uint32_t body : {0u, 1u}) {
                Vec3d at{}, vel{};
                double mass = 0;
                for (int round = 0; round < 2; ++round)
                    for (size_t i = 0; i < q.pos.size(); ++i) {
                        if ((q.meta[i].bits >> 1 & 1u) != body) continue;
                        const double m = q.pos[i].w;
                        const Vec3d x{q.pos[i].x, q.pos[i].y, q.pos[i].z}, v{q.vel[i].x, q.vel[i].y, q.vel[i].z};
                        if (round == 0) {
                            mass += m;
                            at += x * m;
                            vel += v * m;
                            continue;
                        }
                        const Vec3d r = x - at / mass, u = v - vel / mass;
                        out[body].equator += m * (r.x * r.x + r.y * r.y) / 2;
                        out[body].pole += m * r.z * r.z;
                        out[body].spin += m * (r.x * u.y - r.y * u.x);
                        out[body].far = std::max(out[body].far, length(r));
                    }
            }
            return out;
        };
        s.start(15);
        s.cycles(1);
        const auto before = shapes();
        const gpu::SimState first = s.state();
        CHECK_NEAR(before[0].spin / s.staging.target.angularMomentum, 1.0, 0.07);
        CHECK_NEAR(before[1].spin / s.staging.impactor.angularMomentum, 1.0, 0.12);
        double swing[2] = {}, farthest[2] = {}, lost[2] = {};
        while (test::simTime(s.state()) < units::fromHours(3.0)) {
            s.cycles(12);
            const auto now = shapes();
            for (int b : {0, 1}) {
                swing[b] = std::max(swing[b], std::abs(std::sqrt(now[b].equator / before[b].equator) - 1));
                farthest[b] = std::max(farthest[b], now[b].far / before[b].far);
                lost[b] = std::max(lost[b], std::abs(now[b].spin / before[b].spin - 1));
            }
        }
        const double energy = std::abs(test::totalEnergy(s.state()) / test::totalEnergy(first) - 1);
        std::printf("    in 3 h, Earth and Theia: equator changes by %.1f and %.1f %%, farthest particle by %.2f and %.2f, "
                    "spin by %.2f and %.2f %%; energy by %.3f %%\n",
                    100 * swing[0], 100 * swing[1], farthest[0], farthest[1], 100 * lost[0], 100 * lost[1], 100 * energy);
        for (int b : {0, 1}) {
            CHECK_LT(swing[b], 0.08);
            CHECK_LT(farthest[b], 1.15);
            CHECK_LT(lost[b], 0.01);
        }
        CHECK_LT(energy, 0.003);
        CHECK_VALIDATION();
    }
}

TEST("solver/translate and settle mode move nothing but what they say") {
    test::Sim s(test::Sim::defaults(2048));
    s.start(1);
    const test::Particles a = s.particles();
    test::gpu().device.immediate(
        [&](VkCommandBuffer cmd) { s.sim.recordTranslate(cmd, {1, 2, 3}, {-1, 0, 0}); });
    const test::Particles b = s.particles();
    double worst = 0;
    for (size_t i = 0; i < a.pos.size(); ++i) {
        const bool impactor = a.meta[i].bits & 2u;
        const Vec3f d{b.pos[i].x - a.pos[i].x, b.pos[i].y - a.pos[i].y, b.pos[i].z - a.pos[i].z};
        worst = std::max(worst, double(length(d - (impactor ? Vec3f{-1, 0, 0} : Vec3f{1, 2, 3}))));
    }
    CHECK_LT(worst, 1e-5);
    CHECK(sameBytes(a.vel, b.vel));
    test::gpu().device.immediate([&](VkCommandBuffer cmd) { s.sim.recordSettleMode(cmd); });
    CHECK(s.state().velocityKeep < 1.0f);
    CHECK_VALIDATION();
}

// Whoever finds no room in a list searches the tree alone, which takes many times as long. Lists that
// were made for fewer particles once did that to two thirds of them.
TEST("solver/the lists have room for the largest particle count") {
    test::Sim s(test::Sim::defaults(250000));
    s.start(2);
    s.cycles(1);
    const uint32_t groups = s.sim.config().level[GROUP_LEVEL].y, leaves = s.sim.config().level[0].y;
    const auto rows = test::download<gpu::UVec4>(*s.sim.arrays().group, size_t(groups) * GROUP_ROWS);
    uint32_t alone = 0, noNear = 0;
    for (uint32_t g = 0; g < groups; ++g) {
        const gpu::UVec4& used = rows[size_t(g) * GROUP_ROWS];
        alone += used.x == LISTS_NONE;
        noNear += used.z == LISTS_NONE;
    }
    const auto leafRows = test::download<gpu::UVec4>(*s.sim.arrays().leafLists, size_t(leaves) * LEAF_ROWS);
    uint32_t noLeafLists = 0;
    for (uint32_t l = 0; l < leaves; ++l) noLeafLists += leafRows[size_t(l) * LEAF_ROWS].y == LISTS_NONE;
    const auto heads = test::download<test::Meta>(*s.sim.arrays().listHead, s.sim.particles());
    const auto crowded = std::count_if(heads.begin(), heads.end(), [](const test::Meta& h) { return h.id > 4 * LIST_ROWS; });
    std::printf("    of %u groups %u walk alone, %u look for neighbors alone; of %u leaves %u use their group's lists; "
                "%zu particles with crowded lists\n",
                groups, alone, noNear, leaves, noLeafLists, size_t(crowded));
    CHECK_LT(alone, groups / 100);
    CHECK_LT(noNear, groups / 100);
    CHECK_LT(noLeafLists, leaves / 100);
    CHECK_LT(size_t(crowded), heads.size() / 100);
    CHECK_VALIDATION();
}

// Matter that is torn apart is crowded in places, so lists run over there, and what is far off reaches across half of the scene, so
// whole groups have too many leaves near by. All of these once searched the tree one by one, which took longer than all else.
TEST("solver/also in scattered matter every list holds whoever is near, and next to nobody searches alone") {
    constexpr uint32_t n = 24000;
    constexpr double kCloud = 40;  // so many times as wide as the ball in its middle, which is as heavy
    SimSettings settings;
    settings.stars = true;
    settings.particles = n;
    settings.totalMass = units::kSunMass;
    settings.coolingBoost = 0;
    GpuSim sim(test::gpu().device, *test::gpu().sort);
    sim.configure(settings);
    ParticleState matter;
    std::minstd_rand dice(7);
    auto throwOne = [&] { return double(dice() - 1) / double(dice.max()); };
    for (uint32_t i = 0; i < n; ++i) {
        const bool ball = i % 2 == 0;
        const double r = ball ? std::cbrt(throwOne()) : std::pow(kCloud, throwOne()), z = 2 * throwOne() - 1, a = 2 * kPi * throwOne();
        const double flat = r * std::sqrt(1 - z * z), m = sim.config().particleMass;
        matter.posMass.push_back({float(flat * std::cos(a)), float(flat * std::sin(a)), float(r * z), float(m)});
        matter.velU.push_back({0, 0, 0, 0.1f});
        matter.rho.push_back(float(0.5 * n * m / (4 * kPi) / (ball ? 1.0 / 3 : r * r * r * std::log(kCloud))));
        matter.material.push_back(kSilicate);
    }
    gpu::SimState at{};
    at.living = n;
    vk::Buffer staging = test::gpu().device.createBuffer(sim.stagingBytes(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Upload);
    test::gpu().device.immediate([&](VkCommandBuffer cmd) { sim.recordRestore(cmd, staging, matter, at, 1e9); });
    for (int cycle = 0; cycle < 6; ++cycle) test::gpu().device.immediate([&](VkCommandBuffer cmd) { sim.recordFullCycle(cmd); });
    test::gpu().device.destroy(staging);

    const uint32_t groups = sim.config().level[GROUP_LEVEL].y, leaves = sim.config().level[0].y;
    const auto groupRows = test::download<gpu::UVec4>(*sim.arrays().group, size_t(groups) * GROUP_ROWS);
    const auto leafRows = test::download<gpu::UVec4>(*sim.arrays().leafLists, size_t(leaves) * LEAF_ROWS);
    uint32_t lostGroups = 0, lostLeaves = 0, alone = 0;
    for (uint32_t g = 0; g < groups; ++g) lostGroups += groupRows[size_t(g) * GROUP_ROWS].z == LISTS_NONE;
    for (uint32_t l = 0; l < leaves; ++l) lostLeaves += leafRows[size_t(l) * LEAF_ROWS].x == LISTS_NONE;

    const auto heads = test::download<test::Meta>(*sim.arrays().listHead, n);  // entries, and what the list serves
    const auto list = test::download<uint32_t>(*sim.arrays().list, size_t(n + 63) / 64 * 64 * LIST_ROWS * 4);
    const auto pos = test::download<Vec4f>(*sim.arrays().pos, n), pred = test::download<Vec4f>(*sim.arrays().pred, n);
    double push = 0, lost = 0, worst = 0;
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t entries = heads[i].id;
        if (entries > 4 * LIST_ROWS) {
            ++alone;
            continue;
        }
        if (i % 5) continue;
        std::vector<uint32_t> own;
        for (uint32_t e = 0; e < entries; ++e) own.push_back(list[4 * ((size_t(i >> 6) * LIST_ROWS + (e >> 2)) * 64 + (i & 63u)) + (e & 3u)]);
        std::sort(own.begin(), own.end());
        wrong += std::adjacent_find(own.begin(), own.end()) != own.end() || (entries && own.back() >= n);
        double all = 0, missed = 0;
        for (uint32_t j = 0; j < n; ++j) {
            const double r = length(Vec3d{pos[i].x, pos[i].y, pos[i].z} - Vec3d{pos[j].x, pos[j].y, pos[j].z});
            if (r >= 2 * std::max(pred[i].w, pred[j].w)) continue;
            double pair = 0;  // the slopes of both kernels
            for (double h : {double(pred[i].w), double(pred[j].w)}) pair += r * std::pow(std::max(1 - 0.5 * r / h, 0.0), 3) / std::pow(h, 5);
            all += pair;
            if (!std::binary_search(own.begin(), own.end(), j)) missed += pair;
        }
        push += all;
        lost += missed;
        worst = std::max(worst, missed / all);
    }
    std::printf("    of %u groups %u are near too many leaves, of %u leaves %u, of %u particles %u search alone; "
                "lists lack %.1e of all push, of one particle's %.1e at most\n",
                groups, lostGroups, leaves, lostLeaves, n, alone, lost / push, worst);
    CHECK(lostGroups > groups / 20);  // else this would show nothing
    CHECK_LT(lostLeaves, leaves / 20);
    CHECK_LT(alone, n / 200);
    CHECK_LT(wrong, 1);
    CHECK_LT(lost / push, 1e-7);
    CHECK_LT(worst, 1e-3);
    CHECK_VALIDATION();
}

// The order of the particles once made long thin groups of whatever lay off the middle, with several times the lists. A
// crash whose planets drift apart then took twenty times as long.
TEST("solver/planets far off the middle are as little work as in the middle") {
    double usual[3]{};
    for (float away : {0.0f, 5.0f, 20.0f, 250.0f}) {
        test::Sim s(test::Sim::defaults(60000));
        s.start(2);
        test::gpu().device.immediate([&](VkCommandBuffer cmd) {
            s.sim.recordTranslate(cmd, {-0.8f * away, 0.6f * away, 0.05f}, {0.7f * away, -0.6f * away, 0.1f * away});
        });
        s.cycles(3);
        const uint32_t groups = s.sim.config().level[GROUP_LEVEL].y, leaves = s.sim.config().level[0].y;
        const auto rows = test::download<gpu::UVec4>(*s.sim.arrays().group, size_t(groups) * GROUP_ROWS);
        const auto leafRows = test::download<gpu::UVec4>(*s.sim.arrays().leafLists, size_t(leaves) * LEAF_ROWS);
        double pull = 0, near = 0, own = 0;
        uint32_t alone = 0;
        for (uint32_t g = 0; g < groups; ++g) {
            const gpu::UVec4& used = rows[size_t(g) * GROUP_ROWS];
            alone += used.x == LISTS_NONE || used.z == LISTS_NONE;
            pull += used.x == LISTS_NONE ? GROUP_POOL_ROWS : used.x + used.y;
            near += used.z == LISTS_NONE ? GROUP_NEAR_ROWS : used.z;
        }
        for (uint32_t l = 0; l < leaves; ++l) {
            const gpu::UVec4& used = leafRows[size_t(l) * LEAF_ROWS];
            own += used.y == LISTS_NONE ? LEAF_POOL_ROWS : used.y + used.z;
        }
        const double now[3] = {pull / groups, near / groups, own / leaves};
        std::printf("    %3.0f Earth radii off: a group reads %.0f rows for its pull and %.0f for neighbors, a leaf %.0f, %u groups search alone\n", away, now[0], now[1], now[2], alone);
        for (int k = 0; k < 3; ++k) {
            if (away == 0) usual[k] = now[k];
            CHECK_LT(now[k], 1.25 * usual[k]);
        }
        CHECK_LT(alone, groups / 50);
    }
    CHECK_VALIDATION();
}

namespace {

// Blocks of matter around two holes, one step after the other. `off` is by how much the momentum of all of it has changed, `spinOff`
// the same for the spin.
struct Falls {
    static constexpr uint32_t kSide = 16, kParticles = kSide * kSide * kSide;
    static constexpr float kRho = 0.12f;  // that of rock

    SimSettings settings;
    float spacing, wide;
    ParticleState matter;
    gpu::SimState at{};
    std::vector<Vec4f> pos, vel;
    double off = 0, spinOff = 0;

    explicit Falls(double mass) : sim(test::gpu().device, *test::gpu().sort) {
        settings.particles = kParticles;
        settings.totalMass = mass;
        spacing = std::cbrt(float(mass) / kParticles / kRho);
        wide = kSide * spacing;
    }
    ~Falls() { test::gpu().device.destroy(staging); }

    void begin() {
        sim.configure(settings);
        staging = test::gpu().device.createBuffer(sim.stagingBytes(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Upload);
        for (Vec4f& p : matter.posMass) p.w = sim.config().particleMass;
        matter.rho.assign(kParticles, kRho);
        matter.material.assign(kParticles, kSilicate);
        std::copy(settings.holes.begin(), settings.holes.end(), at.hole);
        restore();
        look();
        first = sums;
    }

    // As out of a file.
    void saveAndRestore() {
        const std::vector<test::Meta> meta = test::download<test::Meta>(*sim.arrays().meta, kParticles);
        const std::vector<Vec4f> thermo = test::download<Vec4f>(*sim.arrays().thermo, kParticles);
        for (uint32_t i = 0; i < kParticles; ++i) {
            const uint32_t id = meta[i].id;
            matter.posMass[id] = pos[i];
            matter.velU[id] = vel[i];
            matter.rho[id] = thermo[i].x;
        }
        restore();
    }

    // Returns whether that was the last step of a cycle. After a `cut` one a much shorter one follows.
    bool step(bool cut = false) {
        bool over = false, closes = false;
        test::gpu().device.immediate([&](VkCommandBuffer cmd) {
            if (cut) sim.recordTouches(cmd, std::array{gpu::Touch{at.timeHi, at.timeHi + 1.5f * at.dt, 0.55f * at.dt, 0}});
            closes = sim.recordCycle(cmd, [&](const GpuSim::Slice& s) -> uint32_t {
                if (over) return 0;
                over = s.pass == GpuSim::Pass::Clock;
                return s.count;
            });
            if (closes) sim.recordHandover(cmd);
        });
        look();
        off = std::max(off, length(sums.momentum - first.momentum) / most);
        spinOff = std::max(spinOff, length(sums.spin - first.spin) / (most * wide));
        return closes;
    }

    double swallowed() const { return double(at.hole[0].swallowed) + at.hole[1].swallowed; }

private:
    GpuSim sim;
    vk::Buffer staging;
    struct Sums { Vec3d momentum, spin; } sums, first;
    double most = 0;  // momentum of all matter, if nothing canceled out

    void restore() {
        test::gpu().device.immediate([&](VkCommandBuffer cmd) { sim.recordRestore(cmd, staging, matter, at, 1e9); });
    }

    void look() {
        pos = test::download<Vec4f>(*sim.arrays().pos, kParticles);
        vel = test::download<Vec4f>(*sim.arrays().vel, kParticles);
        at = test::download<gpu::SimState>(sim.stateBuffer(), 1)[0];
        sums = {};
        double all = 0;
        for (const gpu::Hole& h : at.hole) {
            const Vec3d x{h.x, h.y, h.z}, v{h.vx, h.vy, h.vz};
            const double m = double(h.mass) + h.swallowed;
            sums.momentum += v * m;
            sums.spin += cross(x, v) * m + Vec3d{h.spinX, h.spinY, h.spinZ};
        }
        for (uint32_t i = 0; i < kParticles; ++i) {
            const Vec3d one = Vec3d{vel[i].x, vel[i].y, vel[i].z} * double(pos[i].w);
            sums.momentum += one;
            sums.spin += cross(Vec3d{pos[i].x, pos[i].y, pos[i].z}, one);
            all += length(one);
        }
        most = std::max(most, all);
    }
};

}  // namespace

// Each push and pull has two sides. Once a hole had taken in a particle, its neighbors still got the push that they had from
// it, for half of the next step, while it had not pushed back. And a hole got back a rougher sum of its pull than matter felt.
TEST("solver/what falls into holes leaves no push and no pull behind that has only one side") {
    // A hot block that bursts between two holes, and a cold one that hits it.
    Falls f(1e-3);
    gpu::Hole near{}, far{};
    near.mass = 5.0f;
    far.mass = 0.01f;  // two heavy ones would fall toward each other so hard that rounding hides the matter
    near.horizon = far.horizon = 1e-9f;
    near.reach = 0.25f * f.wide;
    far.reach = 0.15f * f.wide;
    near.x = -0.15f * f.wide;
    far.x = 1.2f * f.wide;
    f.settings.holes = {near, far};
    for (uint32_t i = 0; i < f.kParticles; ++i) {
        const bool fast = i >= f.kParticles / 2;
        const float y = f.spacing * (float(i / f.kSide % f.kSide) - 0.5f * f.kSide), z = f.spacing * float(i / f.kSide / f.kSide);
        f.matter.posMass.push_back({f.spacing * float(i % f.kSide), y, z + (fast ? 2.5f * f.spacing : 0), 0});
        f.matter.velU.push_back({0, 0, fast ? -20.0f : 0, fast ? 0.02f : 4.0f});
    }
    f.begin();
    int within = 0, shorter = 0, closing = 0;
    // Right after a hole has taken in something, and after the next push.
    auto run = [&](int steps) {
        for (int k = 0; k < steps; ++k) {
            const double before = f.swallowed();
            const bool closes = f.step(k % 8 == 2);
            if (f.swallowed() > before) ++(closes ? closing : f.at.dt < 0.6f * f.at.dtPrev ? shorter : within);
        }
    };
    run(1 + 4 * 12);
    std::printf("    swallowed %.1f %% in %d steps within a cycle, %d before a shorter one and %d at its end: momentum off by %.1e, spin by %.1e\n",
                100 * f.swallowed() / f.settings.totalMass, within, shorter, closing, f.off, f.spinOff);
    CHECK(shorter > 0 && within > 0 && closing > 0 && f.at.hole[0].swallowed > 0 && f.at.hole[1].swallowed > 0);
    f.saveAndRestore();
    run(1 + 4 * 3);
    std::printf("    three cycles after it was saved: %.1f %%, momentum off by %.1e, spin by %.1e\n",
                100 * f.swallowed() / f.settings.totalMass, f.off, f.spinOff);
    CHECK_LT(f.off, 5e-5);  // lists of neighbors that are three steps old account for 1e-5
    CHECK_LT(f.spinOff, 5e-5);
    CHECK_VALIDATION();
}

// Each hole gets back what matter got from it, and nothing of what came from another one.
TEST("solver/two holes alike with matter in the middle between them go alike ways") {
    Falls f(1.0);
    gpu::Hole left{};
    left.mass = 1.0f;
    left.horizon = 1e-9f;
    left.reach = f.spacing;
    left.x = -8 * f.spacing;
    gpu::Hole right = left;
    right.x = -left.x;
    f.settings.holes = {left, right};
    // A sheet that flies through between them, each particle as far from one as from the other.
    constexpr uint32_t kRow = 64;
    for (uint32_t i = 0; i < f.kParticles; ++i) {
        f.matter.posMass.push_back({0, f.spacing * (float(i % kRow) - 0.5f * (kRow - 1)), f.spacing * (float(i / kRow) - 0.8f * kRow), 0});
        f.matter.velU.push_back({0, 0, std::sqrt(4 / right.x), 0.5f});
    }
    f.begin();
    double apart = 0, fast = 0;
    for (int k = 0; k < 1 + 4 * 20; ++k) {
        f.step(k % 8 == 2);
        const gpu::Hole &a = f.at.hole[0], &b = f.at.hole[1];
        apart = std::max(apart, length(Vec3d{a.vx + b.vx, a.vy - b.vy, a.vz - b.vz}));
        fast = std::max(fast, length(Vec3d{a.vx, a.vy, a.vz}));
    }
    std::printf("    both go up to %.3f fast, never more than %.1e apart; momentum off by %.1e, spin by %.1e\n", fast, apart, f.off, f.spinOff);
    CHECK_LT(apart, 1e-6 * fast);
    CHECK_LT(f.off, 5e-5);
    CHECK_LT(f.spinOff, 5e-5);
    CHECK_VALIDATION();
}

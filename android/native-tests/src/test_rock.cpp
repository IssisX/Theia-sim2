// Measured rock and iron: the table against what is known of them, and the GPU against the CPU.
#include <algorithm>

#include "core/materials.h"
#include "core/rock.h"
#include "core/units.h"
#include "gpu.h"

using namespace theia;

namespace {

constexpr double kJoule = 1.0 / units::kEnergyJkg, kKgM3 = 1.0 / units::kDensityKgM3, kGPa = 1e9 / units::kPressurePa;

struct At {
    RockRow row;
    RockState state;
    uint phase;
    float melted;
};
At at(int material, double rho, double u) {
    At a;
    a.row = rockRow(uint(material), float(rho));
    a.state = rockState(uint(material), a.row, float(rho), float(u));
    a.phase = rockPhase(a.row, a.state, float(u));
    a.melted = rockMelted(a.row, float(u));
    return a;
}

// The density at which matter of this energy has this pressure.
double densityAt(int material, double pressure, double u, double lo, double hi) {
    for (int i = 0; i < 50; ++i) {
        const double mid = 0.5 * (lo + hi);
        (at(material, mid, u).state.pressure < pressure ? lo : hi) = mid;
    }
    return hi;
}

}  // namespace

TEST("rock/every state in reach is a sound one") {
    for (int m = 0; m < 2; ++m) {
        int broken = 0, falling = 0, phases[5]{};
        for (double rho = 1e-7; rho < 24500 * kKgM3; rho *= 1.013) {
            float before = 0;
            for (double extra = 0; extra < 30; extra = 1.03 * extra + 1e-5) {
                const RockRow row = rockRow(uint(m), float(rho));
                const float u = row.least + float(extra);
                const RockState s = rockState(uint(m), row, float(rho), u);
                const float melted = rockMelted(row, u);
                broken += !(s.pressure >= 0 && s.pressure < 1e4f && s.soundSpeed > 0.005f && s.soundSpeed < 50 && s.vapor >= 0 &&
                            s.vapor <= 1 && s.perK > 0 && melted >= 0 && melted <= 1 && s.tempK > 0.99f * float(kColdestK));
                falling += s.tempK < 0.9999f * before;
                before = s.tempK;
                ++phases[rockPhase(row, s, u)];
            }
        }
        CHECK(broken == 0);
        CHECK(falling == 0);
        for (int n : phases) CHECK(n > 100);
    }
}

TEST("rock/melts and boils where it was measured to") {
    struct Known {
        double meltingK, latent, critical, solidDensity, moltenDensity, mistK;
    } known[2] = {{2163, 1.05e6, 6022, 3000, 2640, 3000}, {1590, 0.26e6, 7262, 6900, 6400, 2500}};
    for (int m = 0; m < 2; ++m) {
        const Known& k = known[m];
        // Without pressure, from solid to liquid: the temperature stands still and the heat goes into melting.
        const double solid = k.solidDensity * kKgM3, liquid = k.moltenDensity * kKgM3;
        const At before = at(m, solid, rockEnergyAt(m, float(solid), k.meltingK - 100));
        const RockRow melt = rockRow(uint(m), float(liquid));
        const At during = at(m, liquid, melt.melting + 0.6 * k.latent * kJoule), after = at(m, liquid, melt.molten + 0.03e6 * kJoule);
        std::printf("    %s: melts at %.0f K, takes %.2f MJ/kg, critical at %.0f K\n", m ? "iron" : "rock", during.state.tempK,
                    (melt.molten - melt.melting) / kJoule * 1e-6, melt.critical);
        CHECK(before.phase == PHASE_SOLID && before.melted == 0);
        CHECK(during.phase == PHASE_MELT && during.melted > 0.4f && during.melted < 0.8f);
        CHECK(after.phase == PHASE_MELT && after.melted == 1);
        CHECK_NEAR(during.state.tempK, k.meltingK, 40);
        CHECK_NEAR((melt.molten - melt.melting) / kJoule / k.latent, 1.0, 0.03);
        CHECK_NEAR(melt.critical, k.critical, 4);

        // Thin and hot it is a gas, colder it is mist, and that takes far more heat than melting.
        const double thin = 0.1 * kKgM3;
        const At gas = at(m, thin, rockEnergyAt(m, float(thin), 5500)), mist = at(m, thin, rockEnergyAt(m, float(thin), k.mistK));
        CHECK(gas.phase == PHASE_VAPOR && gas.state.vapor == 1);
        CHECK(mist.phase == PHASE_MIXED && mist.state.vapor > 0.01f && mist.state.vapor < 0.99f);
        CHECK((rockEnergyAt(m, float(thin), 5500) - melt.molten) / kJoule > 4 * k.latent);
        CHECK(gas.state.pressure > 0 && at(m, thin, rockEnergyAt(m, float(thin), 1500)).state.pressure < 1e-3 * gas.state.pressure);
    }
    // Where Earth's core begins, at 136 GPa: rock melts near 4450 K there.
    double u = 0.2;
    for (int i = 0; i < 20; ++i) {
        const At a = at(kSilicate, densityAt(kSilicate, 136 * kGPa, u, 0.1, 0.5), u);
        u = 0.5 * (a.row.melting + a.row.molten);
    }
    const double rho = densityAt(kSilicate, 136 * kGPa, u, 0.1, 0.5);
    std::printf("    rock at 136 GPa: %.0f kg/m3, melts at %.0f K\n", rho / kKgM3, at(kSilicate, rho, u).state.tempK);
    CHECK_NEAR(at(kSilicate, rho, u).state.tempK, 4450, 150);
    CHECK_NEAR(rho / kKgM3, 5250, 200);
}

// The speed of sound squared is how fast pressure rises when matter is squeezed without a loss of heat. That ties three
// columns of the table together, whatever their sources were.
TEST("rock/pressure, energy and speed of sound belong together") {
    for (int m = 0; m < 2; ++m) {
        const double solid = m ? 7200 : 3220;
        std::vector<double> off;
        for (double eta = 1.05; eta < 1.9; eta += 0.017)
            for (double kelvin = 500; kelvin < 12000; kelvin *= 1.07) {
                const double rho = eta * solid * kKgM3, u = rockEnergyAt(m, float(rho), kelvin), d = 0.02;
                const double p = at(m, rho, u).state.pressure;
                const double up = at(m, rho * (1 + d), u + p / rho * d).state.pressure, down = at(m, rho * (1 - d), u - p / rho * d).state.pressure;
                off.push_back(std::abs(std::sqrt(std::max(up - down, 0.0) / (2 * d * rho)) / at(m, rho, u).state.soundSpeed - 1));
            }
        std::sort(off.begin(), off.end());
        std::printf("    %s: speed of sound off by %.1f %% in the middle, %.1f %% for 95 of 100\n", m ? "iron" : "rock",
                    100 * off[off.size() / 2], 100 * off[off.size() * 95 / 100]);
        CHECK_LT(off[off.size() / 2], 0.03);
        CHECK_LT(off[off.size() * 95 / 100], 0.12);
    }
}

TEST("rock/the solver finds the same state for every particle") {
    ImpactParams p = test::Sim::defaults(8192);
    p.measuredRock = true;
    p.velocity = 2.5f;  // fast enough for vapor
    test::Sim s(p);
    s.start(6);
    uint32_t seen[5]{};
    double worstT = 0, worstC = 0;
    size_t otherPhase = 0, all = 0;
    for (int round = 0; round < 6; ++round) {
        const test::Particles q = s.particles();
        for (size_t i = 0; round && i < q.pos.size(); ++i) {
            const At a = at(int(q.meta[i].bits & 1u), q.thermo[i].x, q.aux[i].x);
            worstT = std::max(worstT, std::abs(double(q.aux[i].y) / a.state.tempK - 1));
            worstC = std::max(worstC, std::abs(std::abs(double(q.thermo[i].z)) / a.state.soundSpeed - 1));
            const uint32_t phase = (q.meta[i].bits >> 8) & 0xFFu;
            otherPhase += phase != a.phase;
            ++seen[std::min(phase, 4u)];
            ++all;
        }
        s.cycles(40);
    }
    std::printf("    temperature off by %.1e, sound %.1e; %zu of %zu in another phase; solid %u, melt %u, mist %u, vapor %u, fluid %u\n",
                worstT, worstC, otherPhase, all, seen[0], seen[1], seen[2], seen[3], seen[4]);
    CHECK_LT(worstT, 2e-3);
    CHECK_LT(worstC, 2e-3);
    CHECK(otherPhase * 1000 < all);  // right at a limit
    for (uint32_t n : seen) CHECK(n > 0);
    CHECK_VALIDATION();
}

// Rock that is hotter than its cloud tops shines like them.
TEST("rock/ten times hotter does not shine brighter") {
    const auto radiated = [](double kelvin, float boost) {
        ImpactParams p = test::Sim::defaults(4096);
        p.measuredRock = true;
        p.coolingBoost = boost;
        test::Sim s(p);
        ScenarioBuilder builder;
        s.staging = builder.stage(p);
        std::vector<ParticleInit> init;
        builder.particles(init);
        for (ParticleInit& q : init) q.u = rockEnergyAt(int(q.material & 1u), q.foundRho, kelvin);
        test::gpu().device.immediate([&](VkCommandBuffer cmd) { s.sim.recordUpload(cmd, s.upload, init); });
        test::gpu().device.immediate([&](VkCommandBuffer cmd) { s.sim.recordLaunch(cmd, {}, {}, 1.0, 1.0); });
        s.cycles(2);
        const gpu::SimState st = s.state();
        return (double(st.radiated) + st.radiatedLo) / st.lastCycle;
    };
    const double off = radiated(3000, 0), hot = radiated(3000, 1) - off, hotter = radiated(30000, 1) - radiated(30000, 0),
                 cool = radiated(1150, 1) - radiated(1150, 0);
    std::printf("    from 3000 K to 30000 K the glow grows %.2f times, from 1150 K to 3000 K %.1f times\n", hotter / hot, hot / cool);
    CHECK_NEAR(hotter / hot, 1.0, 0.35);        // the hotter planets swell a little within those steps
    CHECK_NEAR(hot / cool / 16.0, 1.0, 0.15);   // 2300 K against 1150 K, to the fourth power
}

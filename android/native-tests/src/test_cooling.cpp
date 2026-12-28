// Radiative cooling accounts for every joule it removes.
#include "gpu.h"

using namespace theia;

namespace {

struct Run {
    test::Particles p;
    gpu::SimState st;
};

Run run(float boost, int cycles, bool measuredRock) {
    ImpactParams params = test::Sim::defaults(4096);
    params.measuredRock = measuredRock;
    params.coolingBoost = boost;
    test::Sim s(params);
    s.start(0);
    s.cycles(cycles);
    return {s.particles(), s.state()};
}

}  // namespace

TEST("cooling/internal energy lost equals radiated") {
    for (const bool rock : {false, true}) {
        // The first cycle only evaluates forces (dt = 0); the second is the first real one, taken from
        // identical states and too short for the motion to differ, so what was radiated is the difference.
        const Run off = run(0.0f, 2, rock), on = run(500.0f, 2, rock);
        // The ledger is (radiated) - (energy added by the floor u >= u_cold + cv * 150 K). With no
        // cooling only the floor contributes, so it can never be positive.
        CHECK(off.st.radiated <= 0.0f);
        const double removed = double(on.st.radiated) + on.st.radiatedLo - off.st.radiated - off.st.radiatedLo;
        CHECK(removed > 0.0);
        double lost = 0, gained = 0;
        for (size_t i = 0; i < on.p.pos.size(); ++i) {
            const double d = double(off.p.vel[i].w) - on.p.vel[i].w;
            lost += on.p.pos[i].w * d;
            gained += on.p.pos[i].w * std::max(-d, 0.0);  // only through cooler neighbors, within four steps
        }
        std::printf("    floor ledger %.6e, radiated %.6e, internal energy lost %.6e\n", double(off.st.radiated),
                    removed, lost);
        CHECK_LT(gained / removed, 0.01);
        CHECK_NEAR(lost / removed, 1.0, 2e-3);
        CHECK_NEAR(double(off.st.internal) - on.st.internal, lost, 1e-7);
    }
}

TEST("cooling/at the real rate it does not drown in rounding") {
    for (const bool rock : {false, true}) {
        // One step takes a ten-millionth of the heat then, which is what a float can just tell apart.
        const auto radiated = [rock](float boost) {
            const Run on = run(boost, 2, rock), off = run(0.0f, 2, rock);
            return (double(on.st.radiated) + on.st.radiatedLo - off.st.radiated - off.st.radiatedLo) / boost;
        };
        const double real = radiated(1.0f), fast = radiated(500.0f);
        std::printf("    radiated at the real rate, against 500 times faster: %.4f\n", real / fast);
        CHECK_NEAR(real / fast, 1.0, 0.04);  // the last digit of the sum, which the floor is part of, is worth as much
    }
}

TEST("cooling/ledger over many steps") {
    for (const bool rock : {false, true}) {
        // Two runs sort their particles differently and so are pulled a little differently, which alone moves their
        // energies 1e-5 apart. What is radiated has to stand well above that.
        const Run off = run(0.0f, 15, rock), on = run(5000.0f, 15, rock);
        CHECK(off.st.radiated <= 0.0f);
        CHECK(on.st.radiated > off.st.radiated);
        // Over many steps the runs' dynamics differ (cooler gas does less work), so internal energy
        // alone no longer matches. What kinetic + internal + potential lost does.
        const double removed = double(on.st.radiated) - off.st.radiated;
        const double held = [](const gpu::SimState& s) { return double(s.kinetic) + s.internal + s.potential; }(off.st) -
                            [](const gpu::SimState& s) { return double(s.kinetic) + s.internal + s.potential; }(on.st);
        std::printf("    floor ledger %.5e, radiated %.5e, mechanical + internal energy lost %.5e\n",
                    double(off.st.radiated), removed, held);
        CHECK_NEAR(held / removed, 1.0, 0.1);
        CHECK_NEAR(test::totalEnergy(on.st) / test::totalEnergy(off.st), 1.0, 2e-3);
        CHECK_VALIDATION();
    }
}

// Radiative cooling accounts for every joule it removes.
#include "gpu.h"

using namespace theia;

namespace {

struct Run {
    test::Particles p;
    gpu::SimState st;
};

Run run(float boost, int steps) {
    ImpactParams params = test::Sim::defaults(4096);
    params.coolingBoost = boost;
    test::Sim s(params);
    s.start(0);
    s.steps(steps);
    return {s.particles(), s.state()};
}

}  // namespace

TEST("cooling/internal energy lost equals radiated") {
    // The first step only evaluates forces (dt = 0); the second is the first real one, taken
    // from identical states, so the two runs differ by exactly what was radiated.
    const Run off = run(0.0f, 2), on = run(500.0f, 2);
    // The ledger is (radiated) - (energy added by the floor u >= u_cold + cv * 150 K). With no
    // cooling only the floor contributes, so it can never be positive.
    CHECK(off.st.radiated <= 0.0f);
    const double removed = double(on.st.radiated) + on.st.radiatedLo - off.st.radiated - off.st.radiatedLo;
    CHECK(removed > 0.0);
    double lost = 0;
    int warmed = 0;
    for (size_t i = 0; i < on.p.pos.size(); ++i) {
        const double d = double(off.p.vel[i].w) - on.p.vel[i].w;
        lost += on.p.pos[i].w * d;
        warmed += d < 0;
    }
    std::printf("    floor ledger %.6e, radiated %.6e, internal energy lost %.6e\n", double(off.st.radiated),
                removed, lost);
    CHECK(warmed == 0);
    CHECK_NEAR(lost / removed, 1.0, 2e-3);
    CHECK_NEAR(double(off.st.internal) - on.st.internal, lost, 1e-7);
}

TEST("cooling/ledger over many steps") {
    const Run off = run(0.0f, 60), on = run(500.0f, 60);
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

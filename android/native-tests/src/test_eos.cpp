// Equation of state, cold curve, temperature and phase.
#include "check.h"
#include "core/materials.h"
#include "core/units.h"
#include "shared/gas.h"

using namespace theia;

namespace {

float pressure(const Material& m, double rho, double u) { return evalTillotson(m, float(rho), float(u)).pressure; }

}  // namespace

TEST("eos/reference state") {
    const MaterialSet& set = materials();
    const double expected[2] = {3500.0, 7800.0};
    for (int k = 0; k < 2; ++k) {
        const Material& m = set.mat[k];
        CHECK_NEAR(m.rho0 * units::kDensityKgM3, expected[k], 0.01);
        CHECK(pressure(m, m.rho0, 0) == 0.0f);
        CHECK(pressure(m, 1.001 * m.rho0, 0) > 0.0f);
        CHECK(pressure(m, 0.999 * m.rho0, 0) == 0.0f);  // no tensile strength
        CHECK(set.coldEnergy(k, m.rho0) == 0.0f);
        // Bulk sound speed sqrt(A / rho0).
        CHECK_NEAR(evalTillotson(m, m.rho0, 0).soundSpeed / std::sqrt(m.A / m.rho0), 1.0, 1e-3);
    }
}

TEST("eos/sound speed is dP/drho at constant entropy") {
    for (int k = 0; k < 2; ++k) {
        const Material& m = materials().mat[k];
        struct Regime { double eta0, eta1, u0, u1; const char* name; };
        const Regime regimes[] = {
            {1.02, 3.5, 0.0, 2.0 * m.ucv, "compressed"},
            {0.90, 0.99, 0.3 * m.uiv, 0.95 * m.uiv, "expanded cold"},
            {0.15, 0.95, 1.05 * m.uiv, 0.95 * m.ucv, "mixed"},
            {0.05, 0.95, 1.1 * m.ucv, 5.0 * m.ucv, "expanded hot"},
        };
        for (const Regime& r : regimes) {
            int tested = 0;
            double worst = 0;
            for (int i = 0; i <= 12; ++i)
                for (int j = 0; j <= 12; ++j) {
                    const double rho = m.rho0 * (r.eta0 + (r.eta1 - r.eta0) * i / 12.0);
                    const double u = r.u0 + (r.u1 - r.u0) * j / 12.0;
                    const EosResult e = evalTillotson(m, float(rho), float(u));
                    if (e.pressure <= 1e-3 * m.A) continue;
                    const double d = 1e-3 * rho, du = e.pressure * d / (rho * rho);
                    const double c2 =
                        (double(pressure(m, rho + d, u + du)) - pressure(m, rho - d, u - du)) / (2 * d);
                    const double floorC2 = std::max(m.a * (1.0 + m.a) * u,
                                                    (m.A / m.rho0) * (rho > 0.8 * m.rho0 ? 0.25 : 0.0025));
                    const double want = std::max(c2, floorC2);
                    worst = std::max(worst, std::abs(double(e.soundSpeed) * e.soundSpeed / want - 1.0));
                    ++tested;
                }
            std::printf("    material %d %-13s %3d points, worst c^2 error %.2e\n", k, r.name, tested, worst);
            CHECK(tested > 10);
            CHECK_LT(worst, 0.01);
        }
    }
}

TEST("eos/a wisp of vapor is no stiffer than rock") {
    for (int k = 0; k < 2; ++k) {
        const Material& m = materials().mat[k];
        double fastest = 0;
        for (double eta = 1e-6; eta < 0.2; eta *= 1.2)
            for (double gap = 1e-7; gap < 1; gap *= 1.3)  // below the energy at which the last liquid is gone
                fastest = std::max(fastest, double(evalTillotson(m, float(eta * m.rho0), float(m.ucv * (1 - gap))).soundSpeed));
        std::printf("    material %d: at most %.1f km/s\n", k, units::kms(fastest));
        CHECK_LT(units::kms(fastest), 12.0);
    }
}

TEST("eos/pressure is continuous across regime boundaries") {
    for (int k = 0; k < 2; ++k) {
        const Material& m = materials().mat[k];
        const double scale = m.A, d = 2e-6;
        double worst = 0;
        for (int i = 0; i <= 40; ++i) {
            const double u = 3.0 * m.ucv * i / 40.0;
            const double eta = 0.05 + 0.95 * i / 40.0;
            // rho = rho0, and u = uiv and u = ucv on the expanded side.
            worst = std::max(worst, std::abs(double(pressure(m, m.rho0 * (1 + d), u)) - pressure(m, m.rho0 * (1 - d), u)) / scale);
            for (double b : {double(m.uiv), double(m.ucv)})
                worst = std::max(worst, std::abs(double(pressure(m, m.rho0 * eta, b * (1 + d))) -
                                                 pressure(m, m.rho0 * eta, b * (1 - d))) / scale);
        }
        std::printf("    material %d worst jump %.2e of A\n", k, worst);
        CHECK_LT(worst, 1e-4);
    }
}

TEST("eos/cold curve satisfies du/drho = P/rho^2") {
    const MaterialSet& set = materials();
    for (int k = 0; k < 2; ++k) {
        const Material& m = set.mat[k];
        double worst = 0, previous = 0;
        for (int i = 2; i < COLD_SAMPLES - 1; ++i) {
            const double step = (COLD_MAX - 1.0) / (COLD_SAMPLES - 1) * m.rho0;
            const double lo = m.rho0 + i * step, mid = lo + 0.5 * step;
            const double slope = (double(set.cold[k][i + 1]) - set.cold[k][i]) / step;
            const double want = pressure(m, mid, set.coldEnergy(k, float(mid))) / (mid * mid);
            if (i > 8) worst = std::max(worst, std::abs(slope / want - 1.0));
            CHECK(set.cold[k][i + 1] > set.cold[k][i]);
            CHECK(set.cold[k][i] >= previous);
            previous = set.cold[k][i];
        }
        std::printf("    material %d worst slope error %.2e\n", k, worst);
        CHECK_LT(worst, 5e-3);
    }
}

TEST("eos/temperature and phase are monotonic in energy") {
    const MaterialSet& set = materials();
    for (int k = 0; k < 2; ++k) {
        const Material& m = set.mat[k];
        int backwardsT = 0, backwardsPhase = 0;
        for (double eta : {0.01, 0.1, 0.5, 0.84, 0.89, 0.91, 0.95, 1.0, 1.04, 1.1, 1.5, 2.0, 3.0, 4.5}) {
            const float rho = float(eta) * m.rho0;
            float lastT = 0;
            uint32_t lastPhase = 0;
            for (int i = 0; i <= 4000; ++i) {
                const float uth = 4.0f * m.ucv * float(i) / 4000.0f;
                const float u = set.coldEnergy(k, rho) + uth;
                const float t = temperatureK(m, rho, uth);
                const uint32_t phase = phaseOf(m, rho, uth, t, evalTillotson(m, rho, u).pressure);
                backwardsT += t < lastT - 0.01f;
                backwardsPhase += phase < lastPhase;
                lastT = t;
                lastPhase = phase;
            }
        }
        CHECK(backwardsT == 0);
        CHECK(backwardsPhase == 0);
    }
}

// By that the picture tells gas that a shock has hit from gas that was only squeezed or drawn out, see publish_gas.glsl.
TEST("eos/the gas of stars keeps its entropy when it is squeezed or drawn out, and a shock raises it") {
    const auto pressureOver = [](double rho, double u) { return gasState(float(rho), float(u)).pressure / (rho * rho); };
    for (const double million : {0.02, 1.0, 15.0, 60.0}) {
        double off = 0, least = 1e9;
        for (const double first : {0.01, 0.3, 10.0}) {
            const double before = gasEntropy(float(first), float(million)), energy = gasEnergy(float(first), float(million));
            for (const double denser : {0.01, 100.0}) {
                constexpr int kSteps = 2000;
                const double grows = std::pow(denser, 1.0 / kSteps) - 1;
                double rho = first, u = energy;
                for (int i = 0; i < kSteps; ++i) {  // du = P / rho^2 drho
                    const double d = grows * rho, middle = u + 0.5 * d * pressureOver(rho, u);
                    u += d * pressureOver(rho + 0.5 * d, middle);
                    rho += d;
                }
                off = std::max(off, std::abs(gasEntropy(float(rho), gasState(float(rho), float(u)).temperature) - before));
            }
            // A shock that leaves it three times as dense: u' - u = (P + P') / 2 (1 / rho - 1 / rho').
            const double rho = 3 * first, room = 0.5 * (1 / first - 1 / rho), start = energy + room * gasState(float(first), float(energy)).pressure;
            double u = start;
            for (int i = 0; i < 100; ++i) u = start + room * gasState(float(rho), float(u)).pressure;
            least = std::min(least, gasEntropy(float(rho), gasState(float(rho), float(u)).temperature) - before);
        }
        std::printf("    %5.2f million kelvin: kept to %.0e, raised by %.2f or more\n", million, off, least);
        CHECK_LT(off, 0.02);
        CHECK(least > 0.6);
    }
}

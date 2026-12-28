// Hydrostatic profile and particle placement.
#include "check.h"
#include "core/planet.h"
#include "core/rock.h"
#include "core/units.h"

using namespace theia;

TEST("planet/mass, core fraction and particle count") {
    for (double mass : {0.02, 0.13, 0.5, 0.89, 1.0, 2.0})
        for (double core : {0.05, 0.3, 0.7, -0.05, -0.3, -0.7}) {  // the latter of measured rock
            const PlanetProfile p = solveProfile(mass, std::abs(core), core < 0);
            core = std::abs(core);
            CHECK_NEAR(p.mass / mass, 1.0, 1e-3);
            CHECK_NEAR(p.coreMass / p.mass, core, 2e-3);
            CHECK(p.radius > p.coreRadius && p.coreRadius > 0);
            for (uint32_t n : {82u, 1000u, 4096u, 4097u}) {
                const std::vector<ParticleInit> q = placeParticles(p, n, false, 7);
                CHECK(q.size() == n);
                uint32_t iron = 0;
                for (const ParticleInit& i : q) iron += i.material == kTargetCore;
                CHECK_NEAR(double(iron) / n, core, 1.0 / n + 1e-3);
            }
        }
    CHECK(placeParticles(solveProfile(1.0, 0.3), 0, false, 1).empty());
}

TEST("planet/hydrostatic balance and monotonic pressure") {
    for (double mass : {0.13, 1.0, 2.0, -0.13, -1.0, -2.0}) {  // the latter of measured rock
        const PlanetProfile p = solveProfile(std::abs(mass), 0.3, mass < 0);
        double worst = 0, sum = 0;
        int count = 0, rising = 0;
        for (size_t i = 1; i < p.samples.size(); ++i) rising += p.samples[i].pressure > p.samples[i - 1].pressure;
        for (size_t i = 20; i + 2 < p.samples.size(); ++i) {
            const ProfileSample &a = p.samples[i - 1], &b = p.samples[i], &c = p.samples[i + 1];
            if (a.material != c.material || c.r - a.r < 1e-4) continue;
            const double slope = (c.pressure - a.pressure) / (c.r - a.r);
            const double want = -b.rho * b.m / (b.r * b.r);
            const double err = std::abs(slope / want - 1.0);
            worst = std::max(worst, err);
            sum += err;
            ++count;
        }
        std::printf("    M=%.2f R=%.4f central P=%.3f, residual mean %.2e worst %.2e\n", mass, p.radius,
                    p.centralPressure, sum / count, worst);
        CHECK(rising == 0);
        CHECK(count > 100);
        CHECK_LT(sum / count, 2e-3);
        CHECK_LT(worst, 0.02);
    }
}

TEST("planet/one Earth mass has one Earth radius") {
    for (double core : {0.30, 0.325}) {
        const PlanetProfile p = solveProfile(1.0, core);
        std::printf("    core %.3f radius %.4f\n", core, p.radius);
        CHECK_NEAR(p.radius, 1.0, 0.04);
    }
    // Measured rock and iron also get the inside right, as far as earthquakes have shown it.
    const PlanetProfile p = solveProfile(1.0, 0.325, true);
    const auto core = std::find_if(p.samples.begin(), p.samples.end(), [](const ProfileSample& s) { return s.material == kSilicate; });
    const double edge = (core - 1)->rho * units::kDensityKgM3, pressure = core->pressure * units::kPressurePa * 1e-9,
                 middle = p.centralPressure * units::kPressurePa * 1e-9;
    std::printf("    measured: radius %.4f, core up to %.3f, %.0f kg/m3 at its edge, %.0f GPa there and %.0f in the middle\n", p.radius,
                p.coreRadius, edge, pressure, middle);
    CHECK_NEAR(p.radius, 1.0, 0.03);
    CHECK_NEAR(p.coreRadius, 0.546, 0.02);
    CHECK_NEAR(edge, 9900, 300);
    CHECK_NEAR(pressure, 136, 12);  // the mantle here is without iron and so a little too light
    CHECK_NEAR(middle, 364, 25);
    for (const ProfileSample& s : p.samples) {
        const RockRow row = rockRow(uint(s.material), float(s.rho));
        const RockState state = rockState(uint(s.material), row, float(s.rho), float(s.u));
        CHECK(rockPhase(row, state, float(s.u)) == PHASE_SOLID && std::abs(state.tempK / s.tempK - 1) < 0.02);
    }
}

TEST("planet/seeds and center of mass") {
    const PlanetProfile p = solveProfile(0.9, 0.3);
    const auto a = placeParticles(p, 4096, false, 11), b = placeParticles(p, 4096, false, 11),
               c = placeParticles(p, 4096, false, 12);
    CHECK(std::memcmp(a.data(), b.data(), a.size() * sizeof(ParticleInit)) == 0);
    CHECK(std::memcmp(a.data(), c.data(), a.size() * sizeof(ParticleInit)) != 0);
    Vec3d com{};
    int bad = 0;
    for (const ParticleInit& q : a) {
        com += toDouble(q.pos) / double(a.size());
        bad += !(std::isfinite(q.u) && q.rho > 0 && length(q.pos) <= p.radius * 1.001);
    }
    std::printf("    |com| = %.2e R\n", length(com));
    CHECK_LT(length(com), 0.005 * p.radius);
    CHECK(bad == 0);
}

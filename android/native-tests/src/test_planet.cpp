// Hydrostatic profile and particle placement.
#include "check.h"
#include "core/planet.h"

using namespace theia;

TEST("planet/mass, core fraction and particle count") {
    for (double mass : {0.02, 0.13, 0.5, 0.89, 1.0, 2.0})
        for (double core : {0.05, 0.3, 0.7}) {
            const PlanetProfile p = solveProfile(mass, core);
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
    for (double mass : {0.13, 1.0, 2.0}) {
        const PlanetProfile p = solveProfile(mass, 0.3);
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

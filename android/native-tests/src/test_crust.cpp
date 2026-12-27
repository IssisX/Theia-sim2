#include <algorithm>
#include <cmath>
#include <vector>

#include "check.h"
#include "core/crust.h"
#include "core/scenario.h"

using namespace theia;

namespace {

ImpactParams round(uint32_t particles, float ratio) {
    ImpactParams p;
    p.particleCount = particles;
    p.massRatio = ratio;
    return p;
}

}  // namespace

TEST("crust/both planets show slabs and seams, at every size and particle count, and nothing below them") {
    for (uint32_t n : {10000u, 65536u, 250000u})
        for (float ratio : {0.05f, 0.17f, 0.45f}) {
            ScenarioBuilder b;
            const Staging s = b.stage(round(n, ratio));
            std::vector<ParticleInit> at;
            b.particles(at);
            const std::vector<uint8_t> crust = b.crust();
            CHECK(crust.size() == at.size());
            size_t first = 0;
            for (const BodyState& planet : {s.target, s.impactor}) {
                const double spacing = planet.radius * std::cbrt(4.19 / planet.particles);
                size_t skin = 0, seams = 0, dark = 0, deep = 0, plain = 0;
                for (size_t i = first; i < first + planet.particles; ++i) {
                    if (at[i].material & 1) continue;
                    const double depth = planet.radius - length(at[i].pos - toFloat(planet.pos));
                    if (depth < 0.8 * spacing) {
                        ++skin;
                        seams += crust[i] > 200;
                        dark += crust[i] < 90;
                    } else if (depth > std::max(0.1, 1.7 * spacing)) {
                        ++deep;
                        plain += crust[i] == kPlain;
                    }
                }
                std::printf("    %6u particles, ratio %.2f, %s: %5zu on the surface, %.0f %% seam, %.0f %% dark\n", n, ratio,
                            first ? "Theia" : "Earth", skin, 100.0 * double(seams) / double(skin), 100.0 * double(dark) / double(skin));
                CHECK(plain == deep);
                CHECK(seams > skin / 25 && seams < skin * 3 / 5);
                CHECK(dark > skin / 10 && dark < skin * 9 / 10);
                first += planet.particles;
            }
        }
}

TEST("crust/a planet that has turned shows the same marks farther around, counterclockwise") {
    ScenarioBuilder b;
    const Staging s = b.stage(round(20000, 0.3f));
    std::vector<ParticleInit> at;
    b.particles(at);
    const double turned = 1.1;
    const std::vector<uint8_t> before = b.crust(), after = b.crust(turned, turned), otherWay = b.crust(-turned, -turned);
    CHECK(before == b.crust());
    // Every grain of the surface against the one that lies where it has been carried.
    double same = 0, wrong = 0, still = 0;
    size_t grains = 0, first = 0;
    for (const BodyState& planet : {s.target, s.impactor}) {
        const double spacing = planet.radius * std::cbrt(4.19 / planet.particles);
        std::vector<size_t> skin;
        for (size_t i = first; i < first + planet.particles; ++i)
            if (planet.radius - length(at[i].pos - toFloat(planet.pos)) < 0.8 * spacing) skin.push_back(i);
        for (size_t i : skin) {
            const Vec3f p = at[i].pos - toFloat(planet.pos);
            const float c = float(std::cos(turned)), sn = float(std::sin(turned));
            const Vec3f carried = Vec3f{c * p.x - sn * p.y, sn * p.x + c * p.y, p.z} + toFloat(planet.pos);
            const size_t j = *std::min_element(skin.begin(), skin.end(), [&](size_t a, size_t d) {
                return dot(at[a].pos - carried, at[a].pos - carried) < dot(at[d].pos - carried, at[d].pos - carried);
            });
            same += std::abs(int(after[j]) - int(before[i]));
            wrong += std::abs(int(otherWay[j]) - int(before[i]));
            still += std::abs(int(before[j]) - int(before[i]));
            ++grains;
        }
        first += planet.particles;
    }
    std::printf("    %zu grains: marks differ by %.1f where they were carried, by %.1f the other way around, by %.1f without turning\n",
                grains, same / double(grains), wrong / double(grains), still / double(grains));
    CHECK_LT(same, 0.55 * wrong);
    CHECK_LT(same, 0.55 * still);
}

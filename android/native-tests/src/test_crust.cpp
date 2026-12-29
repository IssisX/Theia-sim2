#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>
#include <vector>

#include "check.h"
#include "core/crust.h"
#include "core/scenario.h"
#include "shared/render_types.h"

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

TEST("crust/the net over every layer is closed, faces outward and hangs on particles near it, from the smallest planets on") {
    for (uint32_t n : {2048u, 16384u, 262144u}) {
        ImpactParams p = round(n, n == 2048 ? 0.02f : 0.13f);
        if (n == 2048) p.coreFraction = 0.05f;
        ScenarioBuilder b;
        const Staging s = b.stage(p);
        std::vector<ParticleInit> at;
        b.particles(at);
        const Net net = b.net();
        const std::array<Vec4f, FITS> heat = b.homeHeat();
        for (int k = 0; k < 4; ++k) {
            const Net::Part& part = net.of[k];
            const BodyState& planet = k / 2 ? s.impactor : s.target;
            const double edge = k % 2 ? planet.coreRadius : planet.radius, spacing = planet.radius * std::cbrt(4.19 / planet.particles);
            CHECK(std::isfinite(heat[k].x) && std::isfinite(heat[k].y) && std::isfinite(heat[k].z));
            if (part.cells == 0) {  // too little of it for a skin
                CHECK(n == 2048);
                continue;
            }
            auto way = [&](uint32_t knot) {
                const uint32_t* w = &net.knots[size_t(part.firstKnot + knot) * NET_WORDS];
                float v[3];
                std::memcpy(v, w, sizeof v);
                return Vec3f{v[0], v[1], v[2]};
            };
            std::vector<std::pair<uint32_t, uint32_t>> edges;
            for (uint32_t i = 0; i < part.cells * part.cells * 12; ++i) {
                const uint32_t* t = &net.corners[part.firstCorner + 3 * size_t(i)];
                CHECK(t[0] < part.knots && t[1] < part.knots && t[2] < part.knots);
                const Vec3f a = way(t[0]), c = way(t[1]), d = way(t[2]);
                CHECK(dot(cross(c - a, d - a), a + c + d) > 0);
                for (int e = 0; e < 3; ++e) edges.push_back({t[e], t[(e + 1) % 3]});
            }
            // Closed: every edge is there once in either direction.
            std::vector<std::pair<uint32_t, uint32_t>> back;
            for (auto [x, y] : edges) back.push_back({y, x});
            std::sort(edges.begin(), edges.end());
            std::sort(back.begin(), back.end());
            CHECK(edges == back);
            CHECK(std::adjacent_find(edges.begin(), edges.end()) == edges.end());
            for (uint32_t knot = 0; knot < part.knots; ++knot) {
                CHECK_NEAR(length(way(knot)), 1.0, 1e-5);
                const uint32_t* w = &net.knots[size_t(part.firstKnot + knot) * NET_WORDS];
                uint32_t says = 0;
                for (int j = 0; j < 4; ++j) CHECK(w[4 + j] < part.knots);
                for (uint32_t j = 0; j < NET_NEAR; ++j) {
                    if (w[8 + j] == ~0u) continue;
                    says += w[8 + j] >> 24;
                    const ParticleInit& q = at[w[8 + j] & 0xFFFFFFu];
                    CHECK(q.material == uint32_t(k / 2 * 2 + k % 2));
                    CHECK(length(q.pos - toFloat(planet.pos) - way(knot) * float(edge)) < std::max(4.0 * spacing, 0.6 * edge));
                }
                CHECK(says > 0);
            }
        }
    }
}

TEST("crust/eight planets of a scene each get a net and a crust of their own, and all of it fits") {
    for (const bool alike : {true, false}) {
        ImpactParams p;
        p.particleCount = kMaxParticles;
        for (int k = 0; k < int(kMostBodies); ++k) {
            PlacedBody b;
            b.mass = alike ? 1.0f : 0.05f + 0.3f * float(k * k);
            b.pos = {8.0f * float(k), 0, 0};
            p.bodies.push_back(b);
        }
        ScenarioBuilder b;
        const Staging s = b.stage(p);
        std::vector<ParticleInit> at;
        b.particles(at);
        const Net net = b.net();
        const std::array<Vec4f, FITS> heat = b.homeHeat();
        const std::vector<const BodyState*> planets = s.solid();
        CHECK(planets.size() == kMostBodies);
        CHECK(net.knots.size() <= size_t(NET_KNOTS) * NET_WORDS && net.corners.size() <= NET_CORNERS);
        std::printf("    %.0f %% of the knots and %.0f %% of the corners in use\n", 100.0 * double(net.knots.size()) / double(NET_KNOTS * NET_WORDS),
                    100.0 * double(net.corners.size()) / double(NET_CORNERS));
        for (uint32_t k = 0; k < FITS; ++k) {
            const Net::Part& part = net.of[k];
            CHECK(part.cells > 0 && heat[k].x > 1000);
            for (uint32_t knot = 0; knot < part.knots; ++knot)
                for (uint32_t j = 0; j < NET_NEAR; ++j) {
                    const uint32_t held = net.knots[size_t(part.firstKnot + knot) * NET_WORDS + 8 + j];
                    if (held != ~0u) CHECK(at[held & 0xFFFFFFu].material == k);
                }
        }
        const std::vector<uint8_t> crust = b.crust();
        CHECK(crust.size() == p.particleCount);
    }
}

TEST("crust/the usual temperature of a layer leaves out what is off where rock and iron meet") {
    for (uint32_t n : {16384u, 65536u}) {
        ScenarioBuilder b;
        const Staging s = b.stage(round(n, 0.13f));
        std::vector<ParticleInit> at;
        b.particles(at);
        const std::array<Vec4f, FITS> heat = b.homeHeat();
        const double spacing = s.target.radius * std::cbrt(4.19 / s.target.particles);
        for (uint32_t i = 0; i < s.target.particles; ++i) {
            const int k = at[i].material & 1;
            const double r = length(at[i].pos - toFloat(s.target.pos)), edge = k ? s.target.coreRadius : s.target.radius, x = r * r / (edge * edge);
            const double usual = heat[k].x + heat[k].y * x + heat[k].z * x * x;
            CHECK(usual > 1000 && usual < 8000);
            const bool inside = k ? r > 2.6 * spacing && r < edge - 2 * spacing : r > s.target.coreRadius + 2 * spacing;
            if (inside) CHECK_NEAR(usual, double(at[i].tempK), 0.06 * usual);
        }
    }
}

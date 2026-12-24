// Clump finder and event detector on synthetic bodies with known orbits.
#include <algorithm>
#include <random>

#include "check.h"
#include "core/analysis.h"
#include "core/materials.h"
#include "core/units.h"

using namespace theia;

namespace {

constexpr float kMass = 0.001f;

struct Body {
    Vec3d pos, vel;
    int count = 0, iron = 0;
};

// Lattice balls at the silicate reference spacing: the innermost `iron` particles are iron.
struct World {
    std::vector<uint32_t> material;
    ParticleFrame frame;

    void add(const Body& b) {
        const MaterialSet& set = materials();
        const float spacing = std::cbrt(kMass / set.mat[kSilicate].rho0);
        std::vector<Vec3f> sites;
        const int reach = int(std::cbrt(double(b.count))) + 2;
        for (int x = -reach; x <= reach; ++x)
            for (int y = -reach; y <= reach; ++y)
                for (int z = -reach; z <= reach; ++z) sites.push_back(Vec3f{float(x), float(y), float(z)} * spacing);
        std::stable_sort(sites.begin(), sites.end(), [](const Vec3f& a, const Vec3f& c) { return dot(a, a) < dot(c, c); });
        for (int i = 0; i < b.count; ++i) {
            const uint32_t m = i < b.iron ? kTargetCore : kTargetMantle;
            material.push_back(m);
            frame.pos.push_back(toFloat(b.pos) + sites[size_t(i)]);
            frame.vel.push_back(toFloat(b.vel));
            frame.rho.push_back(set.mat[m & 1u].rho0);
            frame.u.push_back(0.02f);
            frame.heating.push_back(0);
        }
    }
};

const Clump* near(const Analysis& a, const Vec3d& p) {
    for (const Clump& c : a.clumps)
        if (length(c.pos - p) < 0.3) return &c;
    return nullptr;
}

Body planet(int count = 1000) { return {{0, 0, 0}, {0, 0, 0}, count, 300}; }

}  // namespace

TEST("analysis/clumps have the right orbit, composition and kind") {
    const double planetMass = 1.0;
    // A clump on a plunging orbit (periapsis under the surface) falls back and counts as planet.
    const double fallMass = 0.030, mu0 = planetMass + fallMass;
    const Body seed{{6.0, 0, 0}, {0, 0, 0}, 60, 15};
    Body moon = seed, inner{{0, 2.0, 0}, {}, 40, 0}, plunge{{-7.0, 0, 0}, {}, 30, 0}, gone{{0, -8.0, 0}, {}, 20, 5};
    moon.vel = {0, std::sqrt((mu0 + 0.060) / 6.0), 0};
    inner.vel = {-std::sqrt((mu0 + 0.040) / 2.0), 0, 0};
    plunge.vel = {0, -0.2 * std::sqrt((mu0 + fallMass) / 7.0), 0};
    gone.vel = {2.0 * std::sqrt(2 * (mu0 + 0.020) / 8.0), 0, 0};
    World w;
    for (const Body& b : {planet(), moon, inner, plunge, gone}) w.add(b);
    ClumpFinder finder;
    finder.reset(w.material, kMass);
    Analysis a;
    finder.analyze(w.frame, a);  // first frame: the largest satellite is the intact impactor
    CHECK(a.clumps.size() == 5);
    if (a.clumps.size() != 5) return;
    CHECK(a.clumps[0].kind == ClumpKind::Earth && a.clumps[0].id == 1);
    CHECK(a.clumps[1].kind == ClumpKind::Impactor && a.clumps[1].id == 2);
    CHECK_NEAR(a.clumps[0].mass, 1.0, 1e-6);
    CHECK_NEAR(a.clumps[0].ironFraction, 0.3, 1e-6);

    // Once the impactor has been seen to merge, satellites are ordinary clumps.
    World alone;
    alone.add(planet(1000 + 150));
    ClumpFinder fresh;
    fresh.reset(alone.material, kMass);
    Analysis b;
    fresh.analyze(alone.frame, b);
    fresh.reset(w.material, kMass);
    std::vector<uint8_t> none(w.frame.size(), 0);
    fresh.restore(none, b.clumps);
    fresh.analyze(w.frame, b);
    CHECK_NEAR(b.outcome.planetMass, planetMass + fallMass, 1e-6);

    const Clump *m = near(b, moon.pos), *i = near(b, inner.pos), *f = near(b, plunge.pos), *g = near(b, gone.pos);
    CHECK(m && i && f && g);
    if (!(m && i && f && g)) return;
    std::printf("    roche %.3f, planet radius %.3f, moon a %.4f e %.2e T %.3f\n", b.outcome.rocheLimit,
                b.outcome.planetRadius, m->orbit.semiMajor, m->orbit.eccentricity, m->orbit.period);
    CHECK_NEAR(m->mass, 0.060, 1e-6);
    CHECK_NEAR(m->ironFraction, 0.25, 1e-6);
    CHECK_NEAR(m->orbit.semiMajor, 6.0, 0.02);
    CHECK_LT(m->orbit.eccentricity, 5e-3);
    CHECK_NEAR(m->orbit.period / (2 * kPi * std::sqrt(std::pow(m->orbit.semiMajor, 3) / (mu0 + 0.060))), 1.0, 1e-6);
    CHECK_NEAR(m->distance, 6.0, 0.02);
    CHECK(b.outcome.rocheLimit > 2.2 && b.outcome.rocheLimit < 5.0);
    CHECK(m->kind == ClumpKind::MoonSeed);
    CHECK(i->orbit.bound && i->orbit.periapsis > b.outcome.planetRadius && i->kind == ClumpKind::Clump);
    CHECK(f->orbit.bound && f->orbit.periapsis < b.outcome.planetRadius && f->kind == ClumpKind::Clump);
    CHECK(!g->orbit.bound && g->kind == ClumpKind::Escaping);
    CHECK_NEAR(b.outcome.escapingPercent, 100.0 * 20 / 1150, 1e-3);
    CHECK_NEAR(b.outcome.diskMassLunar, 0.100 / units::kLunarMass, 0.01);
    CHECK_NEAR(b.outcome.diskIronFraction, 0.15, 1e-3);
    CHECK_NEAR(b.outcome.moonSeedMassLunar, 0.060 / units::kLunarMass, 0.01);
}

TEST("analysis/bodies are exactly the particles that hang together") {
    // Random balls, some touching, some only just apart, checked against every pair of particles.
    const float link = 1.75f * std::cbrt(kMass / materials().mat[kSilicate].rho0);
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    World w;
    while (w.frame.size() < 3000) {
        const Vec3f center{u(rng) * 2.5f, u(rng) * 2.5f, u(rng) * 2.5f};
        const int count = 5 + int(300 * std::pow(std::abs(u(rng)), 4.0f));
        const float radius = link * 0.4f * std::cbrt(float(count)) * (1.0f + 0.3f * u(rng));
        for (int i = 0; i < count; ++i) {
            Vec3f q;
            do q = {u(rng), u(rng), u(rng)};
            while (dot(q, q) > 1);
            w.add({toDouble(center + q * radius), {0, 0, 0}, 1, 0});
        }
    }
    const uint32_t n = uint32_t(w.frame.size());
    std::vector<uint32_t> group(n, ~0u), size, queue;
    for (uint32_t i = 0; i < n; ++i) {
        if (group[i] != ~0u) continue;
        const uint32_t g = uint32_t(size.size());
        queue.assign(1, i);
        group[i] = g;
        for (size_t at = 0; at < queue.size(); ++at)
            for (uint32_t j = 0; j < n; ++j) {
                const Vec3f d = w.frame.pos[queue[at]] - w.frame.pos[j];
                if (group[j] != ~0u || dot(d, d) >= link * link) continue;
                group[j] = g;
                queue.push_back(j);
            }
        size.push_back(uint32_t(queue.size()));
    }

    ClumpFinder finder;
    finder.reset(w.material, kMass);
    Analysis a;
    finder.analyze(w.frame, a);
    CHECK(a.clumps.size() > 5 && a.clumps.size() < size.size());
    size_t wrong = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t slot = a.membership[i];
        wrong += slot ? a.clumps[slot - 1].count != size[group[i]] : size[group[i]] > a.clumps.back().count;
        for (uint32_t j = 0; j < i; ++j) wrong += slot && (slot == a.membership[j]) != (group[i] == group[j]);
    }
    CHECK(wrong == 0);
}

TEST("analysis/a body that will touch the planet again is neither moon seed nor disk") {
    // Its center clears the surface by 0.24 at the closest point, but it is 0.57 wide.
    const double mass = 0.120, mu = 1.0 + 2 * mass, far = 5.0, close = 1.4;
    Body survivor{{far, 0, 0}, {0, std::sqrt(mu * (2 / far - 2 / (far + close))), 0}, 120, 36};
    World alone, w;
    alone.add(planet(1120));
    w.add(planet());
    w.add(survivor);
    ClumpFinder finder;
    finder.reset(alone.material, kMass);
    Analysis a;
    finder.analyze(alone.frame, a);
    finder.reset(w.material, kMass);
    finder.restore(std::vector<uint8_t>(w.frame.size(), 0), a.clumps);
    finder.analyze(w.frame, a);
    const Clump* c = near(a, survivor.pos);
    CHECK(c != nullptr);
    if (!c) return;
    CHECK(c->distance > a.outcome.rocheLimit && c->orbit.periapsis > a.outcome.planetRadius);
    CHECK_LT(c->orbit.periapsis, a.outcome.planetRadius + c->radius);
    CHECK(c->kind == ClumpKind::Clump);
    CHECK_NEAR(a.outcome.diskMassLunar, 0.0, 1e-9);
    CHECK_NEAR(a.outcome.moonSeedMassLunar, 0.0, 1e-9);
    CHECK_NEAR(a.outcome.planetMass, 1.0 + mass, 1e-6);
}

TEST("analysis/theia on its way in is not counted as disk, debris or planet") {
    // Faster than escape speed, like every canonical approach.
    Body theia{{5.0, 1.0, 0}, {-0.75, 0, 0}, 150, 45};
    World w;
    for (const Body& b : {planet(), theia}) w.add(b);
    ClumpFinder finder;
    finder.reset(w.material, kMass);
    Analysis a;
    finder.analyze(w.frame, a);
    CHECK(a.clumps.size() == 2 && a.clumps[1].kind == ClumpKind::Impactor && !a.clumps[1].orbit.bound);
    CHECK(a.outcome.escapingPercent == 0 && a.outcome.diskMassLunar == 0);
    CHECK_NEAR(a.outcome.planetMass, 1.0, 1e-6);

    // The same body after a hit-and-run does escape.
    finder.restore(a.membership, std::vector<Clump>{});
    finder.analyze(w.frame, a);
    CHECK_NEAR(a.outcome.escapingPercent, 100.0 * 150 / 1150, 1e-3);
}

TEST("analysis/theia counts like any other body once it has missed") {
    // The slingshot can send it anywhere. It keeps its name, because it never touched anything.
    const auto at = [](const Vec3d& pos, const Vec3d& vel) {
        World w;
        for (const Body& b : {planet(), Body{pos, vel, 150, 45}}) w.add(b);
        return w;
    };
    const double share = 100.0 * 150 / 1150, lunar = 0.150 / units::kLunarMass;
    const World in = at({5.0, 1.0, 0}, {-0.75, 0, 0});
    ClumpFinder finder;
    Analysis a;
    const auto see = [&](const World& w) {
        finder.analyze(w.frame, a);
        CHECK(a.clumps.size() == 2 && a.clumps[1].kind == ClumpKind::Impactor && a.clumps[1].id == 2);
    };

    // Past Earth and too fast to come back.
    finder.reset(in.material, kMass);
    see(in);
    CHECK_NEAR(a.outcome.escapingPercent, 0.0, 1e-9);
    see(at({-5.0, 1.0, 0}, {-0.75, 0, 0}));
    CHECK_NEAR(a.outcome.escapingPercent, share, 1e-3);

    // Caught in an orbit that clears the planet: in orbit on the way out and on the way back in,
    // also when the run branches there.
    finder.reset(in.material, kMass);
    see(in);
    see(at({0, 5.0, 0}, {-0.48, 0.05, 0}));
    CHECK_NEAR(a.outcome.diskMassLunar, lunar, 0.01);
    const World back = at({0, 5.0, 0}, {-0.48, -0.05, 0});
    see(back);
    CHECK_NEAR(a.outcome.diskMassLunar, lunar, 0.01);
    const Analysis branch = a;
    finder.reset(in.material, kMass);
    finder.restore(branch.membership, branch.clumps);
    see(back);
    CHECK_NEAR(a.outcome.diskMassLunar, lunar, 0.01);

    // Thrown away from Earth but bound to fall back onto it: its impact is still to come.
    finder.reset(in.material, kMass);
    see(at({5.0, 0, 0}, {0.3, 0.05, 0}));
    CHECK(a.outcome.escapingPercent == 0 && a.outcome.diskMassLunar == 0);
    CHECK_NEAR(a.outcome.planetMass, 1.0, 1e-6);
}

TEST("analysis/the view follows escaping debris only for a while") {
    const Body near{{0, 5.0, 0}, {std::sqrt(1.06 / 5.0), 0, 0}, 60, 0};
    for (const double away : {8.0, 20.0}) {
        World w;
        for (const Body& b : {planet(), near, Body{{-away, 0, 0}, {-1.5, 0, 0}, 40, 0}}) w.add(b);
        ClumpFinder finder;
        finder.reset(w.material, kMass);
        Analysis a;
        finder.analyze(w.frame, a);
        finder.restore(a.membership, std::vector<Clump>{});  // after the impact
        finder.analyze(w.frame, a);
        CHECK_NEAR(a.outcome.escapingPercent, 100.0 * 40 / 1100, 1e-3);
        CHECK_NEAR(a.outcome.extent, away < 10 ? away : 5.0, 0.6);
    }
}

TEST("analysis/identities survive motion and a swap of mass order") {
    World first, second;
    first.add(planet(1000));
    ClumpFinder finder;
    Analysis a, b;
    for (const Body& s : {Body{{6, 0, 0}, {0, 0.4, 0}, 60, 0}, Body{{0, 5, 0}, {-0.45, 0, 0}, 40, 0}}) first.add(s);
    finder.reset(first.material, kMass);
    finder.analyze(first.frame, a);
    CHECK(a.clumps.size() == 3);
    if (a.clumps.size() != 3) return;
    const uint32_t big = a.clumps[1].id, small = a.clumps[2].id;
    CHECK(big != small);

    // Both move; 25 particles pass from the larger to the smaller one.
    second = first;
    for (size_t k = 0; k < second.frame.size(); ++k) {
        Vec3f& p = second.frame.pos[k];
        if (k >= 1000 && k < 1025) p = first.frame.pos[1060 + (k - 1000)] + Vec3f{0, 0, 0.3f} + Vec3f{-1, 0, 0};
        else if (k >= 1060) p = p + Vec3f{-1, 0, 0};
        else if (k >= 1025) p = p + Vec3f{0, 1, 0};
    }
    finder.analyze(second.frame, b);
    const Clump *lost = near(b, {6, 1, 0}), *won = near(b, {-1, 5, 0});
    CHECK(lost && won);
    if (!(lost && won)) return;
    CHECK(won->count > lost->count);
    CHECK(lost->id == big);
    CHECK(won->id == small);
}

TEST("analysis/a new fragment does not take the id of a body that just vanished") {
    World first, second;
    first.add(planet());
    first.add({{6, 0, 0}, {0, 0.4, 0}, 60, 0});
    World alone;
    alone.add(planet());
    ClumpFinder finder;
    Analysis a, b;
    finder.reset(alone.material, kMass);
    finder.analyze(alone.frame, a);
    finder.reset(first.material, kMass);
    finder.restore(std::vector<uint8_t>(first.frame.size(), 0), a.clumps);
    finder.analyze(first.frame, a);
    CHECK(a.clumps.size() == 2);
    const uint32_t old = a.clumps.back().id;
    // The satellite disperses into gas while unrelated planet matter condenses elsewhere.
    second = first;
    for (size_t k = 0; k < second.frame.size(); ++k) {
        if (k >= 1000) second.frame.rho[k] *= 0.01f;
        else if (k >= 960) second.frame.pos[k] = second.frame.pos[k] * 0.3f + Vec3f{0, 8, 0};
    }
    finder.analyze(second.frame, b);
    CHECK(b.clumps.size() == 2);
    CHECK(b.clumps.back().id != old);
}

namespace {

Analysis scene(std::initializer_list<Clump> others) {
    Analysis a;
    Clump earth;
    earth.id = 1;
    earth.kind = ClumpKind::Earth;
    earth.mass = 0.9;
    a.clumps = {earth};
    a.clumps.insert(a.clumps.end(), others);
    a.outcome.planetRadius = 1.0;
    return a;
}

Clump body(uint32_t id, ClumpKind kind, double lunar, double distance) {
    Clump c;
    c.id = id;
    c.kind = kind;
    c.mass = lunar * units::kLunarMass;
    c.distance = distance;
    c.radius = 0.3;
    return c;
}

struct Feed {
    EventDetector detector;
    std::vector<ImpactEvent> events;
    double time = 0, dissipated = 0;
    void operator()(double power, const Analysis& a) {
        time += 1.0;
        dissipated += power;
        ImpactEvent e;
        if (detector.feed(time, dissipated, {float(time), 0, 0}, a, e)) events.push_back(e);
    }
};

}  // namespace

TEST("analysis/events: one peak impact, then one recollision") {
    const Clump theia = body(2, ClumpKind::Impactor, 10, 1.6), moon = body(3, ClumpKind::Clump, 1.2, 1.5);
    Feed f;
    f(0, scene({theia}));
    f(0, scene({theia}));
    f(1, scene({}));       // merged on contact
    f(5, scene({}));       // dissipation peak at t = 4
    f(2, scene({}));
    f(1, scene({moon}));
    f(0.1, scene({moon}));
    f(0.5, scene({}));
    f(2, scene({}));       // second peak at t = 9
    f(0.2, scene({}));
    f(0.1, scene({}));
    CHECK(f.events.size() == 2);
    if (f.events.size() != 2) return;
    CHECK(f.events[0].type == ImpactEvent::Type::PeakImpact);
    CHECK_NEAR(f.events[0].time, 4.0, 1e-9);
    CHECK_NEAR(f.events[0].power, 5.0, 1e-9);
    CHECK_NEAR(f.events[0].massLunar, 10.0, 1e-6);
    CHECK(f.events[1].type == ImpactEvent::Type::Recollision);
    CHECK_NEAR(f.events[1].time, 9.0, 1e-9);
    CHECK_NEAR(f.events[1].massLunar, 1.2, 1e-6);
}

TEST("analysis/events: a clump dispersing far away or a tiny one is silent") {
    Feed f;
    f(0, scene({body(2, ClumpKind::Impactor, 10, 1.6)}));
    f(5, scene({}));
    f(1, scene({}));
    CHECK(f.events.size() == 1);
    f(0, scene({body(3, ClumpKind::Clump, 1.0, 8.0), body(4, ClumpKind::Clump, 0.1, 1.4)}));
    f(3, scene({}));
    f(0.1, scene({}));
    CHECK(f.events.size() == 1);
}

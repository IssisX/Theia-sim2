// Two small, cold worlds: units of their own, and rock that holds its shape.
#include <algorithm>
#include <array>

#include "core/analysis.h"
#include "core/materials.h"
#include "core/strength.h"
#include "core/units.h"
#include "gpu.h"

using namespace theia;

namespace {

ImpactParams smallCrash(uint32_t particles, float angleDeg) {
    ImpactParams p = test::Sim::defaults(particles);
    p.totalMass = kSmallMass;
    p.angleDeg = angleDeg;
    p.velocity = 1.0f;
    p.massRatio = 0.2f;
    return p;
}

// Everything in id order, as a recorded moment gives it to the solver. `edit`: changes to position, velocity and bits.
template <class Edit>
ParticleState stateOf(const test::Particles& q, Edit edit) {
    ParticleState s;
    const size_t n = q.pos.size();
    s.posMass.resize(n);
    s.velU.resize(n);
    s.rho.resize(n);
    s.material.resize(n);
    for (size_t k = 0; k < n; ++k) {
        const uint32_t id = q.meta[k].id;
        s.posMass[id] = q.pos[k];
        s.velU[id] = q.vel[k];
        s.rho[id] = q.thermo[k].x;
        s.material[id] = q.meta[k].bits & 0xFFFF0003u;
        edit(s.posMass[id], s.velU[id], s.material[id]);
    }
    return s;
}

void putBack(test::Sim& s, const ParticleState& state) {
    const gpu::SimState at = s.state();
    test::gpu().device.immediate([&](VkCommandBuffer cmd) { s.sim.recordRestore(cmd, s.upload, state, at, 1e9); });
}

// How far the matter of the target reaches along x, over how far it reaches across.
double lengthOf(const test::Particles& q, const Vec3d& at) {
    double along = 0, across = 0;
    for (size_t i = 0; i < q.pos.size(); ++i) {
        if (q.meta[i].bits >> 1 & 1u) continue;
        const Vec3d r = Vec3d{q.pos[i].x, q.pos[i].y, q.pos[i].z} - at;
        along += r.x * r.x;
        across += 0.5 * (r.y * r.y + r.z * r.z);
    }
    return std::sqrt(along / across);
}

}  // namespace

TEST("small/two worlds of Pluto's size are cold, solid, and as dense as rock and iron are") {
    const ImpactParams p = sanitized(smallCrash(4096, 45));
    CHECK(p.small() && !sanitized(test::Sim::defaults(4096)).small());
    const units::Unit unit = p.unit();
    ScenarioBuilder builder;
    const Staging& s = builder.stage(p);
    const double miles = unit.length / units::kMile;
    const double kg = (s.target.mass + s.impactor.mass) * unit.mass() * units::kEarthMassKg;
    std::printf("    %.0f and %.0f miles in radius, %.2e kg together, they meet at %.0f mph\n", s.target.radius * miles,
                s.impactor.radius * miles, kg, units::mph(s.approach.impactSpeed * unit.length));
    CHECK_NEAR(kg / 1.303e22, 1.0, 0.1);  // Pluto
    CHECK(s.target.radius * miles > 500 && s.target.radius * miles < 700);
    CHECK_NEAR(s.approach.impactSpeed / s.escapeSpeed, 1.0, 1e-3);
    std::vector<ParticleInit> init;
    builder.particles(init);
    int wrong = 0;
    for (const ParticleInit& q : init) {
        const double tempK = particleTempK(materials(true), q.material, q.rho, q.u), rho = q.rho * units::kDensityKgM3;
        wrong += !(tempK > 200 && tempK < 420);
        wrong += (q.material & 1u) == kIron ? !(rho > 7000 && rho < 8600) : !(rho > 2600 && rho < 3700);
    }
    CHECK(wrong == 0);
}

// Pulled long by a quarter and left alone: that is a mountain of a few hundred miles. Its own pull makes a planet as big
// and as hot as Earth round in an hour, and it swings on. Rock as cold as this bears it.
TEST("small/a small world keeps a shape that is not round, one like Earth does not") {
    for (const bool small : {true, false}) {
        ImpactParams p = small ? smallCrash(4096, 45) : test::Sim::defaults(4096);
        p.coolingBoost = 0;
        p.custom = true;  // so far apart that each is alone
        p.customPos = {60, 0, 0};
        test::Sim s(p);
        s.start(6);
        s.cycles(1);
        const Vec3d at = s.staging.target.pos;
        const ParticleState pulled = stateOf(s.particles(), [&](Vec4f& x, Vec4f& v, uint32_t bits) {
            v.x = v.y = v.z = 0;
            if (bits >> 1 & 1u) return;
            x.x = float(at.x + (x.x - at.x) * 1.25);
            x.y = float(at.y + (x.y - at.y) / std::sqrt(1.25));
            x.z = float(at.z + (x.z - at.z) / std::sqrt(1.25));
        });
        putBack(s, pulled);
        s.cycles(1);
        const double before = lengthOf(s.particles(), at), begin = test::simTime(s.state()), e0 = test::totalEnergy(s.state());
        double least = before, most = before;
        while (test::simTime(s.state()) < begin + units::fromHours(1.0)) {
            s.cycles(small ? 8 : 2);
            const double now = lengthOf(s.particles(), at);
            least = std::min(least, now);
            most = std::max(most, now);
        }
        const double energy = std::abs(test::totalEnergy(s.state()) / e0 - 1);
        std::printf("    %s: length over width %.3f, within an hour between %.3f and %.3f; energy off by %.3f %%\n",
                    small ? "small, cold" : "like Earth", before, least, most, 100 * energy);
        if (small) CHECK(least > 1 + 0.8 * (before - 1) && most < 1 + 1.1 * (before - 1));
        else CHECK_LT(least, 1.05);
        CHECK_LT(energy, 0.003);
    }
    CHECK_VALIDATION();
}

// The force between particles has their pressure in it too, but divided by a correction for uneven neighborhoods. Rock
// knows nothing of that: it bears what the pressure in it allows.
TEST("small/broken rock bears what the pressure in it allows, also where its neighborhood is uneven") {
    test::Sim s(smallCrash(4096, 45));
    s.start(6);
    while (test::simTime(s.state()) < s.staging.approach.contactTime + units::fromHours(0.25)) s.cycles(4);
    putBack(s, stateOf(s.particles(), [](Vec4f&, Vec4f&, uint32_t& bits) { bits |= 0xFFFF0000u; }));  // all of it broken
    s.cycles(3);
    const test::Particles q = s.particles();
    const size_t n = q.pos.size();
    const std::vector<Vec4f> rows = test::download<Vec4f>(*s.sim.arrays().stress, 3 * (n + 1));  // see sim_hydro.glsl
    const Material rock = materials(true).mat[kSilicate];
    const RockStrength r = rockStrength({units::kSmallLength});
    auto bears = [&](float pressure, float tempK) {
        const double whole = r.frictionWhole * pressure / (1 + r.frictionWhole * pressure / r.strongest);
        return std::min(r.frictionBroken * double(pressure), whole) * std::tanh(r.softens * (meltingK(rock, pressure) / tempK - 1.0));
    };
    int sliding = 0, uneven = 0;
    double most = 0;
    for (size_t k = 0; k < n; ++k) {
        const Vec4f &a = rows[n + 1 + 2 * k], &b = rows[n + 2 + 2 * k];
        const double size = std::sqrt(0.5 * (a.x * a.x + a.y * a.y + a.z * a.z) + a.w * a.w + b.x * b.x + b.y * b.y);
        if (size == 0) continue;
        const float rho = q.thermo[k].x, tempK = q.aux[k].y, pressure = evalTillotson(rock, rho, q.aux[k].x).pressure;
        const double share = size / bears(pressure, tempK);
        most = std::max(most, share);
        if (share < 0.999) continue;
        ++sliding;
        uneven += std::abs(q.thermo[k].y * rho * rho / pressure - 1) > 0.05;
    }
    std::printf("    %d particles bear all they can, of %d of them the corrected pressure is off by 5 %% or more; most %.4f\n", sliding, uneven, most);
    CHECK(sliding > 100 && uneven > 20);
    CHECK_LT(most, 1.02);  // a low pressure is the small difference of two densities, and some GPUs divide loosely
}

TEST("small/a crash keeps energy, momentum and spin, and what broke in it stays broken in a run that goes on from there") {
    test::Sim s(smallCrash(4096, 45));
    s.start(6);
    s.cycles(1);
    const gpu::SimState first = s.state();
    const double e0 = test::totalEnergy(first), contact = s.staging.approach.contactTime;
    const Vec3d l0{first.angX, first.angY, first.angZ};
    const double impactorMomentum = s.staging.impactor.mass * length(s.staging.impactor.vel);
    double worstE = 0, worstL = 0, worstP = 0;
    auto run = [&](double hours) {
        for (int k = 0; k < 400 && test::simTime(s.state()) < contact + units::fromHours(hours); ++k) {
            s.cycles(4);
            const gpu::SimState st = s.state();
            worstE = std::max(worstE, std::abs(test::totalEnergy(st) - e0) / std::abs(e0));
            worstL = std::max(worstL, length(Vec3d{st.angX, st.angY, st.angZ} - l0) / length(l0));
            worstP = std::max(worstP, length(Vec3d{st.momX, st.momY, st.momZ}) / impactorMomentum);
        }
    };
    // How broken the rock is, of each particle: whole rock 0, and one where nothing holds but friction.
    auto broken = [&] {
        const test::Particles q = s.particles();
        std::vector<float> b(q.pos.size(), -1.0f);
        for (size_t k = 0; k < b.size(); ++k)
            if ((q.meta[k].bits & 1u) == kSilicate) b[q.meta[k].id] = float(q.meta[k].bits >> 16) / 65535;
        return b;
    };
    auto share = [](const std::vector<float>& b, float over) {
        const auto rock = std::count_if(b.begin(), b.end(), [](float x) { return x >= 0; });
        return double(std::count_if(b.begin(), b.end(), [&](float x) { return x > over; })) / double(rock);
    };
    const std::vector<float> whole = broken();
    run(0.5);
    const std::vector<float> after = broken();
    std::printf("    broken at the start %.1f %%, half an hour after the hit %.1f %%\n", 100 * share(whole, 0.5f), 100 * share(after, 0.5f));
    CHECK_LT(share(whole, 0.5f), 0.1);
    CHECK(share(after, 0.5f) > 0.8);
    std::printf("    drift: energy %.4f %%, spin %.4f %%, momentum %.2e of the impactor's\n", 100 * worstE, 100 * worstL, worstP);
    CHECK_LT(worstE, 0.003);
    CHECK_LT(worstL, 0.005);
    CHECK_LT(worstP, 5e-3);

    putBack(s, stateOf(s.particles(), [](Vec4f&, Vec4f&, uint32_t) {}));
    s.cycles(2);
    const std::vector<float> again = broken();
    int healed = 0;
    for (size_t i = 0; i < again.size(); ++i) healed += after[i] > 0 && again[i] < after[i] - 1e-3f;
    std::printf("    healed by going on from there: %d of %.0f\n", healed, share(after, 0.0f) * double(after.size()));
    CHECK_LT(healed, double(after.size()) / 500);  // what has melted since is whole when it freezes
    CHECK_VALIDATION();
}

// Before they touch nothing happens to them that would need the solver, see Staging::coast(). It must not matter who took them there.
TEST("small/two worlds that fly to their crash get there as the solver would have brought them, turning, in a fraction of the steps") {
    ImpactParams p = smallCrash(4096, 45);
    p.targetSpin = 5;
    p.impactorSpin = -4;
    test::Sim solved(p), flown(p);
    const std::vector<Waypoint> way = solved.staging.coast(0);
    CHECK(way.size() > 5 && way.back().time < solved.staging.approach.contactTime);
    CHECK(length(way.back().pos) > 1.03 * solved.staging.contactDistance);
    const double end = way.back().time;
    for (test::Sim* s : {&solved, &flown}) s->start(20);
    std::vector<FlightPoint> legs;
    const double f1 = p.massRatio, f2 = 1 - f1;
    for (const Waypoint& w : way) legs.push_back({w.time, {toFloat(w.pos * -f1), toFloat(w.pos * f2)}, {toFloat(w.vel * -f1), toFloat(w.vel * f2)}});
    flown.sim.fly(legs);
    flown.cycles(int(way.size()));  // the first one finds the forces at the start
    solved.cycles(1);
    const gpu::SimState begun = solved.state(), there = flown.state();
    CHECK_NEAR(test::simTime(there), end, 1e-4);
    CHECK(there.step <= 1 && there.dt > 0);
    int steps = 0;
    while (test::simTime(solved.state()) < end) solved.cycles(1), steps += GpuSim::kCycle;
    while (test::simTime(flown.state()) < test::simTime(solved.state())) flown.cycles(1);

    // Both at the moment of the first of them, in id order.
    const double at = test::simTime(solved.state()), ahead = test::simTime(flown.state()) - at;
    struct Body { Vec3d pos, vel; double turns = 0; std::vector<Vec3d> matter; };
    auto bodies = [](const test::Particles& q, double back) {
        std::array<Body, 2> out;
        std::vector<size_t> where(q.pos.size());
        for (size_t k = 0; k < where.size(); ++k) where[q.meta[k].id] = k;
        for (int pass = 0; pass < 2; ++pass)
            for (const size_t k : where) {
                Body& b = out[q.meta[k].bits >> 1 & 1u];
                const Vec3d v{q.vel[k].x, q.vel[k].y, q.vel[k].z}, x = Vec3d{q.pos[k].x, q.pos[k].y, q.pos[k].z} - v * back;
                if (pass == 0) b.pos += x, b.vel += v, b.matter.push_back(x);
                else b.turns += cross(x - b.pos, v - b.vel).z;
                if (pass == 0 && k == where.back())
                    for (Body& each : out) each.pos = each.pos / double(each.matter.size()), each.vel = each.vel / double(each.matter.size());
            }
        return out;
    };
    const std::array<Body, 2> a = bodies(solved.particles(), 0), b = bodies(flown.particles(), ahead);
    const Vec3d wayA = a[1].pos - a[0].pos, wayB = b[1].pos - b[0].pos, speedA = a[1].vel - a[0].vel, speedB = b[1].vel - b[0].vel;
    std::printf("    %d steps saved; places %.4f of the distance apart, speeds %.4f of the speed\n", steps, length(wayA - wayB) / length(wayA), length(speedA - speedB) / length(speedA));
    CHECK(steps > 300);
    CHECK_LT(length(wayA - wayB), 0.01 * length(wayA));
    CHECK_LT(length(speedA - speedB), 0.01 * length(speedA));
    for (int k = 0; k < 2; ++k) {
        double sum = 0;
        for (size_t i = 0; i < a[k].matter.size(); ++i) {
            const Vec3d off = (a[k].matter[i] - a[k].pos) - (b[k].matter[i] - b[k].pos);
            sum += dot(off, off);
        }
        const double off = std::sqrt(sum / double(a[k].matter.size())) / (k ? flown.staging.impactor.radius : flown.staging.target.radius);
        std::printf("    world %d: its matter %.4f of its radius off, its spin %.4f of it\n", k + 1, off, b[k].turns / a[k].turns - 1);
        CHECK_LT(off, 0.08);  // they give way a little to the pull of each other
        CHECK_NEAR(b[k].turns / a[k].turns, 1.0, 0.02);
    }
    const gpu::SimState ended = solved.state(), landed = flown.state();
    const double e0 = test::totalEnergy(begun);
    std::printf("    energy off by %.4f %% solved, %.4f %% flown\n", 100 * (test::totalEnergy(ended) / e0 - 1), 100 * (test::totalEnergy(landed) / e0 - 1));
    CHECK_NEAR(test::totalEnergy(landed) / e0, 1.0, 0.002);
    CHECK_VALIDATION();
}

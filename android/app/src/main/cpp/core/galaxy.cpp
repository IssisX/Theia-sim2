#include "core/galaxy.h"

#include "core/units.h"
#include "shared/galaxy.h"

namespace theia {
namespace {

constexpr double kKpc = 0.1, kSuns = 1e10 * units::kSunEarths / units::kGalaxies.mass();  // a thousand parsecs, ten billion suns
constexpr double kEnd = 6.5;       // lengths of a disc, nothing is further out
constexpr double kBallEnd = 12.0;  // and of a ball
constexpr double kCalm = 1.15;     // stars move about in a disc so much that it just does not fall apart into lumps (Toomre's Q)
constexpr double kStarArms = 0.35, kGasArms = 0.7;
constexpr double kShares[] = {0.31, 0.47};  // of the particles are gas and stars
constexpr uint32_t kWhole = 512;   // particles, so that no part of the tree has two sorts in it

// The mass inside a radius (after Hernquist 1990 in a ball), all of it where the part ends.
double inBall(const GalaxyModel::Part& p, double r) {
    const auto upTo = [](double x) { return x * x / ((1 + x) * (1 + x)); };
    return p.mass * upTo(std::min(r / p.length, kBallEnd)) / upTo(kBallEnd);
}
double upToLengths(double x) { return 1 - std::exp(-x) * (1 + x); }
double inDisc(const GalaxyModel::Part& p, double r) { return p.mass * upToLengths(std::min(r / p.length, kEnd)) / upToLengths(kEnd); }
// And per area at that radius of a disc.
double thickness(const GalaxyModel::Part& p, double r) {
    return r > kEnd * p.length ? 0 : p.mass / (2 * kPi * p.length * p.length * upToLengths(kEnd)) * std::exp(-r / p.length);
}

// How a galaxy pulls, by the distance from its middle.
class Field {
public:
    explicit Field(const GalaxyModel& g) : g_(g) {
        for (int k = 0; k < kRows; ++k) {
            const double r = at(k);
            const double soft = std::pow(r * r + kGalaxySoftness * kGalaxySoftness, 1.5), ball = (inBall(g.dark, r) + inBall(g.bulge, r)) * r / soft;
            circle2_[k] = r * (ball + discPull(g.disc, 0.6 * g.height, r) + discPull(g.gas, 0.2 * g.height, r));
        }
        // From far outside in: how deep it is there, and how fast the particles of a ball move about so that it stays as large.
        double deep = g.mass() / at(kRows - 1), dark = 0, bulge = 0;
        for (int k = kRows - 1; k >= 0; --k) {
            const double r = at(k), pull = (inBall(g.dark, r) + inBall(g.bulge, r) + inDisc(g.disc, r) + inDisc(g.gas, r)) / (r * r), dr = r * (kStep - 1);
            deep += pull * dr;
            dark += dense(g.dark, r) * pull * dr;
            bulge += dense(g.bulge, r) * pull * dr;
            escape2_[k] = 2 * deep;
            dark2_[k] = dark / dense(g.dark, r);
            bulge2_[k] = bulge / dense(g.bulge, r);
        }
    }
    double circle2(double r) const { return look(circle2_, r); }  // the speed squared of what circles in the plane of the disc
    double escape2(double r) const { return look(escape2_, r); }
    double dark2(double r) const { return look(dark2_, r); }      // of every direction's share in it
    double bulge2(double r) const { return look(bulge2_, r); }
    // How often in 2 pi something swings in and out that does not quite circle, squared.
    double swing2(double r) const {
        const double e = 0.05 * r, turn2 = circle2(r) / (r * r);
        return std::max((circle2(r + e) - circle2(r - e)) / (2 * e * r) + 2 * turn2, 0.3 * turn2);
    }

private:
    static constexpr int kRows = 190;
    static constexpr double kFirst = 0.002, kStep = 1.06;
    using Table = std::array<double, kRows>;
    static double at(int k) { return kFirst * std::pow(kStep, k); }
    static double dense(const GalaxyModel::Part& p, double r) { return 1 / (r * std::pow(r + p.length, 3)); }
    static double look(const Table& t, double r) {
        const double f = std::clamp(std::log(r / kFirst) / std::log(kStep), 0.0, kRows - 1.001);
        const int k = int(f);
        return t[size_t(k)] + (t[size_t(k) + 1] - t[size_t(k)]) * (f - k);
    }
    // Toward its middle in its plane, ring by ring, finer where a ring and a part of it are near.
    static double discPull(const GalaxyModel::Part& p, double thick, double r) {
        constexpr int kRings = 40, kParts = 32;
        const double end = kEnd * p.length, soft2 = kGalaxySoftness * kGalaxySoftness + thick * thick;
        if (r > 1.5 * end) return p.mass / (r * r);
        double sum = 0;
        for (const double far : {-std::min(r, end), end - r})
            for (int i = 0; i < kRings && std::abs(far) > 0; ++i) {
                const double t = (i + 0.5) / kRings, ring = r + far * t * t * t;
                if (ring <= 0 || ring > end) continue;
                double part = 0;
                for (int j = 0; j < kParts; ++j) {
                    const double s = (j + 0.5) / kParts, c = std::cos(kPi * s * s * s);
                    part += s * s * (r - ring * c) / std::pow(r * r + ring * ring - 2 * r * ring * c + soft2, 1.5);
                }
                sum += thickness(p, ring) * ring * part * t * t * std::abs(far);
            }
        return sum * 2 * 3 * kPi / kParts * 3 / kRings;
    }

    GalaxyModel g_;
    Table circle2_{}, escape2_{}, dark2_{}, bulge2_{};
};

class Maker {
public:
    Maker(const GalaxyModel& g, uint32_t which, Prng& rng, std::vector<ParticleInit>& out) : g_(g), field_(g), which_(which), rng_(rng), out_(out) {}

    void disc(uint32_t count, bool gas) {
        const GalaxyModel& m = g_;
        const GalaxyModel::Part& p = gas ? m.gas : m.disc;
        const double height = gas ? m.height / 3 : m.height, strength = gas ? kGasArms : kStarArms;
        for (uint32_t i = 0; i < count; ++i) {
            double r;
            do r = -std::log((1 - rng_.uniform()) * (1 - rng_.uniform())) * p.length;
            while (r > kEnd * p.length);
            r = std::max(r, 1e-3);
            double z;
            do z = height * std::atanh(2 * rng_.uniform() - 1);
            while (!(std::abs(z) < 4 * height));
            // Arms trail behind the way it turns. In the middle there are none.
            const double wound = -std::log(r / m.disc.length) / std::tan(m.pitch), much = strength * std::min(r / m.disc.length, 1.0);
            double a = 2 * kPi * rng_.uniform();
            a -= much / m.arms * std::sin(m.arms * (a - wound));

            const double circle2 = field_.circle2(r), swing2 = field_.swing2(r), turn2 = circle2 / (r * r), here = thickness(m.disc, r);
            double out = 0, along = std::sqrt(circle2), up = 0;
            if (!gas) {
                const double wide = std::min(kCalm * 3.36 * here / std::sqrt(swing2), 0.45 * along);
                // Those from further in are slower here, and there are more of them.
                const double mean2 = circle2 + wide * wide * (1 - swing2 / (4 * turn2) - 2 * r / p.length);
                out = wide * normal();
                along = std::sqrt(std::max(mean2, 0.05 * circle2)) + wide * std::sqrt(swing2 / (4 * turn2)) * normal();
                up = std::sqrt(kPi * (here + thickness(m.gas, r)) * height) * normal();
            }
            const double c = std::cos(a), s = std::sin(a);
            const double dense = thickness(p, r) / (2 * height) / std::pow(std::cosh(z / height), 2);
            put({r * c, r * s, z}, {out * c - along * s, out * s + along * c, up}, gas ? GALAXY_GAS : GALAXY_DISC, dense);
        }
    }

    void ball(uint32_t count, bool dark) {
        const GalaxyModel::Part& p = dark ? g_.dark : g_.bulge;
        for (uint32_t i = 0; i < count; ++i) {
            double q, r;
            do {
                q = std::sqrt(rng_.uniform());
                r = p.length * q / (1 - q);
            } while (!(r < kBallEnd * p.length));
            r = std::max(r, 1e-3);
            const Vec3d way = anywhere();
            const double each = std::sqrt(dark ? field_.dark2(r) : field_.bulge2(r)), most2 = 0.9 * field_.escape2(r);
            Vec3d v;
            do v = Vec3d{normal(), normal(), normal()} * each;
            while (dot(v, v) > most2);
            put(way * r, v, dark ? GALAXY_DARK : GALAXY_BULGE, p.mass * p.length / (2 * kPi * r * std::pow(r + p.length, 3)));
        }
    }

private:
    double normal() { return std::sqrt(-2 * std::log(1 - rng_.uniform())) * std::cos(2 * kPi * rng_.uniform()); }
    Vec3d anywhere() {
        const double z = 2 * rng_.uniform() - 1, a = 2 * kPi * rng_.uniform(), s = std::sqrt(std::max(1 - z * z, 0.0));
        return {s * std::cos(a), s * std::sin(a), z};
    }
    void put(const Vec3d& pos, const Vec3d& vel, uint32_t part, double dense) {
        ParticleInit q{};
        q.pos = toFloat(pos);
        q.vel = toFloat(vel);
        q.material = part | which_ << GALAXY_WHICH;
        q.rho = q.foundRho = float(dense);
        q.u = part == GALAXY_GAS ? galaxyEnergy(q.rho) : 0.0f;
        q.tempK = part == GALAXY_GAS ? 1e4f : 0.0f;
        out_.push_back(q);
    }

    const GalaxyModel& g_;
    Field field_;
    uint32_t which_;
    Prng& rng_;
    std::vector<ParticleInit>& out_;
};

}  // namespace

// After McMillan 2017 and Klypin, Zhao & Somerville 2002, their dark matter a little lighter: here they fly past each other sooner.
GalaxyModel milkyWay() {
    return {{0.9 * kSuns, 3.8 * kKpc}, {4.2 * kSuns, 3.0 * kKpc}, {0.9 * kSuns, 0.55 * kKpc}, {95 * kSuns, 28 * kKpc}, 0.2 * kKpc, 2, 0.30};
}
GalaxyModel andromeda() {
    return {{1.2 * kSuns, 5.6 * kKpc}, {7.0 * kSuns, 4.6 * kKpc}, {1.8 * kSuns, 0.9 * kKpc}, {130 * kSuns, 34 * kKpc}, 0.26 * kKpc, 2, 0.24};
}

bool isAndromeda(double mass) { return mass > std::sqrt(milkyWay().mass() * andromeda().mass()); }

GalaxyModel galaxyOf(double mass) {
    GalaxyModel g = isAndromeda(mass) ? andromeda() : milkyWay();
    const double heavier = mass / g.mass(), larger = std::cbrt(heavier);
    for (GalaxyModel::Part* p : {&g.gas, &g.disc, &g.bulge, &g.dark}) p->mass *= heavier, p->length *= larger;
    g.height *= larger;
    return g;
}

Vec3d GalaxyPlace::turned(const Vec3d& v) const {
    const double cl = std::cos(lean), sl = std::sin(lean), ct = std::cos(toward), st = std::sin(toward);
    const double y = cl * v.y - sl * v.z, z = sl * v.y + cl * v.z;
    return {ct * v.x - st * y, st * v.x + ct * y, z};
}

constexpr double kSteps = 4096;  // of a half turn, and of a whole one
uint32_t liesAs(double lean, double toward) {
    const double around = toward / (2 * kPi);
    return uint32_t(std::clamp(std::lround(lean / kPi * kSteps), 0l, long(kSteps) - 1)) | uint32_t(std::lround((around - std::floor(around)) * kSteps)) % uint32_t(kSteps) << 12;
}
double leanOf(uint32_t lies) { return (lies & 4095) * kPi / kSteps; }
double towardOf(uint32_t lies) { return (lies >> 12 & 4095) * 2 * kPi / kSteps; }

void put(std::span<ParticleInit> particles, std::span<const GalaxyPlace> places) {
    for (ParticleInit& q : particles) {
        const GalaxyPlace& g = places[q.material >> GALAXY_WHICH];
        q.pos = toFloat(g.turned(toDouble(q.pos)) + g.pos);
        q.vel = toFloat(g.turned(toDouble(q.vel)) + g.vel);
    }
}

GalaxyParticles makeGalaxies(std::span<const GalaxyModel> models, uint32_t count, uint64_t seed) {
    GalaxyParticles made;
    GalaxySplit& out = made.split;
    const auto whole = [&](double share) { return std::max(uint32_t(std::lround(share * count / kWhole)), 1u) * kWhole; };
    out.gas = whole(kShares[0]);
    out.starsEnd = out.gas + whole(kShares[1]);
    made.all.reserve(count);
    std::array<double, 3> all{};
    for (const GalaxyModel& g : models) {
        all[0] += g.gas.mass;
        all[1] += g.disc.mass + g.bulge.mass;
        all[2] += g.dark.mass;
    }
    const std::array<uint32_t, 3> many{out.gas, out.starsEnd - out.gas, count - out.starsEnd};
    for (size_t k = 0; k < 3; ++k) out.mass[k] = all[k] / many[k];

    Prng rng(seed);
    std::vector<Maker> makers;
    makers.reserve(models.size());
    for (size_t k = 0; k < models.size(); ++k) makers.emplace_back(models[k], uint32_t(k), rng, made.all);
    for (size_t sort = 0; sort < 3; ++sort) {
        // As many as it takes for the mass, without a rest that nobody gets.
        double upTo = 0;
        uint32_t given = 0;
        const auto share = [&](double mass) {
            upTo += mass;
            const uint32_t until = uint32_t(std::min<long>(std::lround(upTo / out.mass[sort]), many[sort])), n = until - given;
            given = until;
            return n;
        };
        for (size_t k = 0; k < models.size(); ++k) {
            const GalaxyModel& m = models[k];
            if (sort == 0) makers[k].disc(share(m.gas.mass), true);
            if (sort == 1) makers[k].disc(share(m.disc.mass), false), makers[k].ball(share(m.bulge.mass), false);
            if (sort == 2) makers[k].ball(share(m.dark.mass), true);
        }
    }
    return made;
}

}  // namespace theia

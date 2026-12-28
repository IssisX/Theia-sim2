#include "core/planet.h"

#include <cassert>

#include "core/rock.h"
#include "core/units.h"

namespace theia {
namespace {

constexpr double kSurfaceTempK = 1900.0;  // partially molten magma-ocean surface
constexpr double kCoreRefTempK = 2600.0;  // iron temperature at reference density
constexpr double kColdSurfaceK = 250.0, kColdCoreK = 340.0;  // the same in a small world
// The same for measured rock and iron, without pressure: hot, but not melted yet.
constexpr double kMeasuredSurfaceK = 1900.0, kMeasuredCoreK = 1580.0;

// Density as a function of pressure along an adiabat T = T0 * (rho / rho_ref).
class Adiabat {
public:
    Adiabat(int material, double refTempK, bool small) : refT_(refTempK) {
        const MaterialSet& set = materials(small);
        const Material& m = set.mat[material];
        rho0_ = m.rho0;
        double prevP = -1.0;
        for (int i = 0; i < kN; ++i) {
            double eta = 0.75 + (4.0 - 0.75) * i / (kN - 1);
            double rho = eta * m.rho0;
            double p = evalTillotson(m, float(rho), set.energyAt(material, float(rho), float(tempAt(rho)))).pressure;
            if (p > prevP && p > 0.0) {
                if (rho_.empty() && i > 0) {  // start exactly at the zero-pressure density
                    rho_.push_back(rho);
                    p_.push_back(0.0);
                }
                rho_.push_back(rho);
                p_.push_back(p);
                prevP = p;
            }
        }
    }
    // Measured rock, squeezed without a loss or gain of heat from where it has this temperature and no pressure.
    struct Measured { int material; double tempK; };
    explicit Adiabat(const Measured& m) : mat_(m.material), refT_(0), rho0_(materials().mat[m.material].rho0) {
        const auto pressure = [&](double rho, double u) { return double(rockStateOf(mat_, float(rho), float(u)).pressure); };
        double lo = 0.5 * materials().mat[mat_].rho0, hi = 1.2 * materials().mat[mat_].rho0;
        for (int i = 0; i < 40; ++i) {
            const double mid = 0.5 * (lo + hi);
            (pressure(mid, rockEnergyAt(mat_, float(mid), m.tempK)) < 1e-6 ? lo : hi) = mid;
        }
        double rho = hi, u = rockEnergyAt(mat_, float(hi), m.tempK), p = 0.0;
        constexpr double kStep = 1.0 / 800;
        while (rho < 4.0 * hi / 1.2) {
            rho_.push_back(rho);
            p_.push_back(p);
            t_.push_back(rockStateOf(mat_, float(rho), float(u)).tempK);
            u_.push_back(u);
            do {
                const double half = rho * (1 + 0.5 * kStep), uHalf = u + pressure(rho, u) / (rho * rho) * (half - rho);
                u += pressure(half, uHalf) / (half * half) * rho * kStep;
                rho *= 1 + kStep;
            } while (pressure(rho, u) <= p);
            p = pressure(rho, u);
        }
    }
    double tempAt(double rho) const { return t_.empty() ? refT_ * rho / rho0_ : at(t_, rho); }
    double energyAt(double rho) const { return u_.empty() ? 0.0 : at(u_, rho); }
    double density(double p) const {
        if (p <= 0.0) return rho_.front();
        auto it = std::upper_bound(p_.begin(), p_.end(), p);
        if (it == p_.end()) return rho_.back();
        size_t i = size_t(it - p_.begin());
        double f = (p - p_[i - 1]) / (p_[i] - p_[i - 1]);
        return rho_[i - 1] + f * (rho_[i] - rho_[i - 1]);
    }

private:
    double at(const std::vector<double>& v, double rho) const {
        const size_t i = std::clamp<size_t>(size_t(std::upper_bound(rho_.begin(), rho_.end(), rho) - rho_.begin()), 1, rho_.size() - 1);
        return v[i - 1] + (v[i] - v[i - 1]) * std::clamp((rho - rho_[i - 1]) / (rho_[i] - rho_[i - 1]), 0.0, 1.0);
    }

    static constexpr int kN = 1200;
    int mat_;
    double refT_, rho0_;
    std::vector<double> rho_, p_, t_, u_;  // the last two only of measured rock
};

const Adiabat& adiabat(int material, bool measured, bool small) {
    if (measured) {
        static const Adiabat silicate(Adiabat::Measured{kSilicate, kMeasuredSurfaceK});
        static const Adiabat iron(Adiabat::Measured{kIron, kMeasuredCoreK});
        return material == kIron ? iron : silicate;
    }
    static const Adiabat silicate(kSilicate, kSurfaceTempK, false), iron(kIron, kCoreRefTempK, false);
    static const Adiabat coldSilicate(kSilicate, kColdSurfaceK, true), coldIron(kIron, kColdCoreK, true);
    return material == kIron ? small ? coldIron : iron : small ? coldSilicate : silicate;
}

// Integrates outward from the center. Returns the mass enclosed where the pressure vanishes.
double integrate(double pc, double coreMass, double massCap, bool measured, bool small, PlanetProfile* out) {
    const auto along = [=](int material) -> const Adiabat& { return adiabat(material, measured, small); };
    double r = 0.0, m = 0.0, p = pc;
    double coreRadius = 0.0;
    constexpr double dr = 1.0 / 1200.0;
    int material = coreMass > 0.0 ? kIron : kSilicate;
    while (p > 0.0 && m < massCap) {
        const double rho = along(material).density(p);
        if (out) out->samples.push_back({r, m, rho, along(material).tempAt(rho), p, material, along(material).energyAt(rho)});
        const double rm = r + 0.5 * dr;
        const double mHalf = m + 2.0 * kPi * rm * rm * rho * dr;
        const double pMid = p - 0.5 * dr * rho * mHalf / (rm * rm);
        const double rhoMid = along(material).density(std::max(pMid, 0.0));
        const double dm = 4.0 * kPi * rm * rm * rhoMid * dr;
        double step = 1.0;
        if (material == kIron && m + dm >= coreMass) step = (coreMass - m) / dm;
        const double dp = dr * step * rhoMid * (m + 0.5 * dm * step) / (rm * rm);
        if (p - dp <= 0.0) {
            const double f = p / dp;
            r += dr * step * f;
            m += dm * step * f;
            p = 0.0;
            break;
        }
        r += dr * step;
        m += dm * step;
        p -= dp;
        if (step < 1.0) {
            coreRadius = r;
            if (out) out->samples.push_back({r, m, rhoMid, along(material).tempAt(rhoMid), p, material, along(material).energyAt(rhoMid)});
            material = kSilicate;
        }
    }
    if (out) {
        const double rho = along(material).density(0.0);
        out->samples.push_back({r, m, rho, along(material).tempAt(rho), 0.0, material, along(material).energyAt(rho)});
        out->mass = m;
        out->radius = r;
        out->coreRadius = coreRadius;
        out->coreMass = coreMass;
        out->centralPressure = pc;
    }
    return m;
}

// Particles of one material spread evenly over a sphere around the planet's center.
struct Shell {
    int material;
    uint32_t count;
    double r, rho;
    float u;
    double foundRho = 0, surface = 0;
};

// The solver's kernel for smoothing length 1, and the integral of W(x) x dx from x to its end.
constexpr double kWendland = 21.0 / (16.0 * kPi);
double kernel(double x) {
    const double s = std::max(0.0, 1.0 - 0.5 * x);
    return kWendland * s * s * s * s * (2.0 * x + 1.0);
}
double kernelTail(double x) {
    const double s = std::max(0.0, 1.0 - 0.5 * x);
    return kWendland * s * s * s * s * s * (4.0 - 6.0 * s + 16.0 / 7.0 * s * s);
}

// What the solver's sums over neighbors come to, which are the same all over a shell: the density with the smoothing
// length that belongs to it, and the surface weight, the slope of the matter around it.
void lookAround(std::vector<Shell>& shells, double particleMass) {
    std::vector<double> h(shells.size());
    // Calls `add` with the kernel's average over each shell in reach, as seen from shell `a`, and its slope outward.
    auto around = [&](size_t a, auto add) {
        const double least = 1e-3 * h[a];  // the particle in the middle is a shell too
        const double ra = std::max(shells[a].r, least), ih = 1.0 / h[a];
        for (const Shell& b : shells) {
            const double rb = std::max(b.r, least), apart = std::abs(ra - rb), across = ra + rb;
            if (apart * ih >= 2.0) continue;
            const double share = 0.5 / (ra * rb);
            const double mean = share * ih * (kernelTail(apart * ih) - kernelTail(across * ih));
            const double slope = share * ih * ih * ih * (across * kernel(across * ih) - (ra - rb) * kernel(apart * ih)) - mean / ra;
            add(b, mean, slope);
        }
    };
    for (size_t a = 0; a < shells.size(); ++a) {
        double rho = shells[a].rho;
        for (int round = 0; round < 12; ++round) {
            h[a] = kSmoothing * std::cbrt(particleMass / rho);
            rho = 0;
            around(a, [&](const Shell& b, double mean, double) { rho += particleMass * b.count * mean; });
        }
        shells[a].foundRho = rho;
    }
    for (size_t a = 0; a < shells.size(); ++a) {
        // Iron only knows the way out of its core.
        around(a, [&](const Shell& b, double, double slope) {
            if (shells[a].material == kSilicate || b.material == kIron)
                shells[a].surface -= particleMass * h[a] * b.count / b.foundRho * slope;
        });
    }
}

}  // namespace

PlanetProfile solveProfile(double mass, double coreFraction, bool measuredRock, bool small) {
    const double coreMass = mass * std::clamp(coreFraction, 0.0, 0.95);
    double lo = 1e-6, hi = 8.0;
    for (int i = 0; i < 48; ++i) {
        const double mid = std::sqrt(lo * hi);
        (integrate(mid, coreMass, mass * 1.5, measuredRock, small, nullptr) < mass ? lo : hi) = mid;
    }
    PlanetProfile p;
    p.small = small;
    p.samples.reserve(2000);
    integrate(std::sqrt(lo * hi), coreMass, mass * 1.5, measuredRock, small, &p);
    p.measuredRock = measuredRock;
    return p;
}

std::vector<ParticleInit> placeParticles(const PlanetProfile& p, uint32_t count, bool impactor, uint64_t seed) {
    std::vector<ParticleInit> out;
    out.reserve(count);
    if (count == 0) return out;
    Prng rng(seed);
    const double mp = p.mass / count;
    const uint32_t coreCount = uint32_t(std::lround(p.coreMass / mp));
    const MaterialSet& set = materials(p.small);

    struct Layer { int material; uint32_t count; size_t begin, end; };
    size_t split = 0;
    while (split < p.samples.size() && p.samples[split].material == kIron) ++split;
    const Layer layers[2] = {{kIron, coreCount, 0, split}, {kSilicate, count - coreCount, split, p.samples.size()}};

    std::vector<Shell> shells;
    for (const Layer& layer : layers) {
        if (layer.count == 0 || layer.end - layer.begin < 2) continue;
        // xi counts isotropic particle spacings through the layer; shells sit at equal steps of xi.
        std::vector<double> xi(layer.end - layer.begin, 0.0);
        for (size_t i = 1; i < xi.size(); ++i) {
            const ProfileSample& a = p.samples[layer.begin + i - 1];
            const ProfileSample& b = p.samples[layer.begin + i];
            xi[i] = xi[i - 1] + (b.r - a.r) / std::cbrt(mp / (0.5 * (a.rho + b.rho)));
        }
        const int steps = std::max(1, int(std::lround(xi.back())));
        auto sampleAt = [&](double target) {
            size_t i = size_t(std::lower_bound(xi.begin(), xi.end(), target) - xi.begin());
            i = std::clamp<size_t>(i, 1, xi.size() - 1);
            const ProfileSample& a = p.samples[layer.begin + i - 1];
            const ProfileSample& b = p.samples[layer.begin + i];
            const double span = xi[i] - xi[i - 1];
            const double f = span > 0 ? std::clamp((target - xi[i - 1]) / span, 0.0, 1.0) : 0.0;
            ProfileSample s = a;
            s.r = a.r + f * (b.r - a.r);
            s.m = a.m + f * (b.m - a.m);
            s.rho = a.rho + f * (b.rho - a.rho);
            s.tempK = a.tempK + f * (b.tempK - a.tempK);
            s.u = a.u + f * (b.u - a.u);
            return s;
        };
        const double m0 = p.samples[layer.begin].m;
        const double layerMass = p.samples[layer.end - 1].m - m0;
        uint32_t placed = 0;
        for (int s = 0; s < steps; ++s) {
            const ProfileSample outer = sampleAt(xi.back() * (s + 1) / steps);
            uint32_t target = s + 1 == steps ? layer.count
                                             : uint32_t(std::lround((outer.m - m0) / layerMass * layer.count));
            target = std::min(target, layer.count);
            const uint32_t n = target - placed;
            placed = target;
            if (n == 0) continue;
            const ProfileSample mid = sampleAt(xi.back() * (s + 0.5) / steps);
            shells.push_back({layer.material, n, n == 1 && s == 0 ? 0.0 : mid.r, mid.rho,
                              p.measuredRock ? float(mid.u) : set.energyAt(layer.material, float(mid.rho), float(mid.tempK))});
        }
    }
    lookAround(shells, mp);

    for (const Shell& s : shells) {
        ParticleInit q{};
        q.u = s.u;
        q.material = uint32_t(s.material) | (impactor ? 2u : 0u);
        q.rho = float(s.rho);
        q.foundRho = float(s.foundRho);
        if (p.measuredRock) {
            const RockRow row = rockRow(uint(s.material), q.foundRho);
            const RockState state = rockState(uint(s.material), row, q.foundRho, s.u);
            q.tempK = state.tempK;
            q.phase = rockPhase(row, state, s.u);
        } else {
            const Material& m = set.mat[size_t(s.material)];
            const float heat = std::max(s.u - set.coldEnergy(s.material, q.foundRho), m.cv * kColdestK);
            q.tempK = temperatureK(m, q.foundRho, heat);
            q.phase = phaseOf(m, q.foundRho, heat, q.tempK, evalTillotson(m, q.foundRho, s.u).pressure);
        }

        // Fibonacci sphere with a random orientation per shell, so shells do not align.
        const double a0 = 2.0 * kPi * rng.uniform();
        const double cb = 2.0 * rng.uniform() - 1.0, sb = std::sqrt(std::max(0.0, 1.0 - cb * cb));
        const double a1 = 2.0 * kPi * rng.uniform();
        const double ca = std::cos(a1), sa = std::sin(a1);
        constexpr double kGolden = 2.39996322972865332;
        for (uint32_t k = 0; k < s.count; ++k) {
            const double z = s.count == 1 ? 0.0 : 1.0 - (2.0 * k + 1.0) / s.count;
            const double rho = std::sqrt(std::max(0.0, 1.0 - z * z));
            const double phi = kGolden * k + a0;
            const Vec3d d{rho * std::cos(phi), rho * std::sin(phi), z};
            const Vec3d t{d.x * cb + d.z * sb, d.y, -d.x * sb + d.z * cb};  // tilt about y
            const Vec3d w{t.x * ca - t.y * sa, t.x * sa + t.y * ca, t.z};   // spin about z
            q.pos = toFloat(w * s.r);
            q.surface = toFloat(w * s.surface);
            out.push_back(q);
        }
    }
    assert(out.size() == count);
    return out;
}

}  // namespace theia

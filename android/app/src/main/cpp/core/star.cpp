#include "core/star.h"

#include "core/shells.h"
#include "core/units.h"
#include "shared/gas.h"

namespace theia {
namespace {

constexpr double kSolar = units::kSunMass;
constexpr double kCoreShare = 0.35;  // of the mass of a star like the Sun, inside a fifth of its radius

// 0 for the smallest stars, whose gas churns from the middle to the surface, 1 from the Sun up.
double layered(double mass) { return std::clamp((mass / kSolar - 0.35) / 0.55, 0.0, 1.0); }

// Density and enclosed mass by radius, all three as shares of central density, whole mass and radius.
struct Polytrope {
    std::vector<double> r, rho, m;
    double middle = 0;  // central density over the mean

    explicit Polytrope(double n) {
        // Lane and Emden's equation, from the middle to where the density vanishes.
        double x = 0, y = 1, q = 0;  // q = -x^2 dy/dx
        constexpr double dx = 1.0 / 2000;
        const auto slope = [n](double at, double yy, double qq, double& dy, double& dq) {
            dy = at > 0 ? -qq / (at * at) : 0.0;
            dq = at * at * std::pow(std::max(yy, 0.0), n);
        };
        while (true) {
            r.push_back(x);
            rho.push_back(std::pow(y, n));
            m.push_back(q);
            double a, b, c, d, e, f, g, h;
            slope(x, y, q, a, b);
            slope(x + dx / 2, y + a * dx / 2, q + b * dx / 2, c, d);
            slope(x + dx / 2, y + c * dx / 2, q + d * dx / 2, e, f);
            slope(x + dx, y + e * dx, q + f * dx, g, h);
            const double next = y + dx / 6 * (a + 2 * c + 2 * e + g);
            if (next <= 0) {
                const double part = y / (y - next);
                x += part * dx;
                q += part * dx / 6 * (b + 2 * d + 2 * f + h);
                break;
            }
            y = next;
            q += dx / 6 * (b + 2 * d + 2 * f + h);
            x += dx;
        }
        r.push_back(x);
        rho.push_back(0);
        m.push_back(q);
        middle = x * x * x / (3 * q);
        for (double& v : r) v /= x;
        for (double& v : m) v /= q;
    }
};

double at(const std::vector<double>& x, const std::vector<double>& y, double where) {
    const size_t i = std::clamp<size_t>(size_t(std::upper_bound(x.begin(), x.end(), where) - x.begin()), 1, x.size() - 1);
    const double span = x[i] - x[i - 1];
    return y[i - 1] + (y[i] - y[i - 1]) * (span > 0 ? std::clamp((where - x[i - 1]) / span, 0.0, 1.0) : 0.0);
}

// The energy at which gas of this density has this pressure.
double energyFor(double rho, double pressure) {
    double lo = 0, hi = 3 * pressure / rho;
    for (int i = 0; i < 60; ++i) {
        const double mid = 0.5 * (lo + hi);
        (gasState(float(rho), float(mid)).pressure < pressure ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

}  // namespace

double starRadius(double mass) {
    const double suns = mass / kSolar;
    return std::pow(suns, suns < 1 ? 0.8 : 0.57);
}

Star makeStar(double mass, uint32_t count, double soft, uint64_t seed) {
    Star s;
    s.mass = mass;
    s.radius = starRadius(mass);
    const double round = layered(mass);
    const Polytrope shape(1.5 + 1.5 * round);
    s.centralDensity = shape.middle * mass / (4.0 / 3.0 * kPi * s.radius * s.radius * s.radius);
    s.coreMass = kCoreShare * round * mass;

    // The weight above each radius, from the outside in.
    const size_t samples = shape.r.size();
    std::vector<double> pressure(samples, 0.0);
    for (size_t i = samples - 1; i > 0; --i) {
        const double r = 0.5 * (shape.r[i] + shape.r[i - 1]) * s.radius, m = 0.5 * (shape.m[i] + shape.m[i - 1]) * mass;
        const double rho = 0.5 * (shape.rho[i] + shape.rho[i - 1]) * s.centralDensity;
        pressure[i - 1] = pressure[i] + rho * m / (r * r) * (shape.r[i] - shape.r[i - 1]) * s.radius;
    }
    s.centralK = 1e6 * gasState(float(s.centralDensity), float(energyFor(s.centralDensity, pressure[0]))).temperature;
    if (count == 0) return s;

    // Shells at equal steps of the distance between particles.
    const double mp = mass / count;
    std::vector<double> steps(samples, 0.0);
    for (size_t i = 1; i < samples; ++i)
        steps[i] = steps[i - 1] + (shape.r[i] - shape.r[i - 1]) * s.radius / std::cbrt(mp / (0.5 * (shape.rho[i] + shape.rho[i - 1]) * s.centralDensity));
    std::vector<Shell> shells;
    const uint32_t core = uint32_t(std::lround(s.coreMass / mp));
    const int all = std::max(2, int(std::lround(steps.back())));
    uint32_t placed = 0;
    for (int k = 0; k < all; ++k) {
        const double outer = at(steps, shape.m, steps.back() * (k + 1) / all), middle = at(steps, shape.r, steps.back() * (k + 0.5) / all);
        const uint32_t upTo = k + 1 == all ? count : std::min(count, uint32_t(std::lround(outer * count)));
        if (upTo == placed) continue;
        const double rho = std::max(at(shape.r, shape.rho, middle), 1e-9) * s.centralDensity, p = std::max(at(shape.r, pressure, middle), 0.0);
        shells.push_back({0, upTo - placed, upTo == 1 ? 0.0 : middle * s.radius, rho, float(energyFor(rho, p))});
        placed = upTo;
    }
    restShells(shells, mp, soft);

    placed = 0;
    for (Shell& shell : shells) {
        // A shell is all core or not at all.
        shell.material = placed + shell.count / 2 < core ? 1 : 0;
        placed += shell.count;
    }
    lookAround(shells, mp);
    for (size_t k = 1; k < shells.size(); ++k)
        if (shells[k - 1].material && !shells[k].material) s.coreRadius = 0.5 * (shells[k - 1].r + shells[k].r);
    s.surfaceDensity = shells.back().foundRho;

    Prng rng(seed);
    s.particles.reserve(count);
    for (const Shell& shell : shells) {
        ParticleInit q{};
        q.u = shell.u;
        q.material = uint32_t(shell.material);
        q.rho = q.foundRho = float(shell.foundRho);
        q.tempK = 1e6f * gasState(q.rho, q.u).temperature;
        q.phase = PHASE_VAPOR;
        placeShell(shell, q, rng, s.particles);
    }
    return s;
}

}  // namespace theia

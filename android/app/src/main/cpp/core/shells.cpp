#include "core/shells.h"

#include "shared/gas.h"

namespace theia {
namespace {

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

// The kernel's average over shell `b`, as seen from shell `a` with smoothing length `h`, how it slopes outward, and how it
// changes with h.
struct Seen { double mean = 0, slope = 0, byH = 0; };
Seen seen(const Shell& a, const Shell& b, double h) {
    const double least = 1e-3 * h;  // the particle in the middle is a shell too
    const double ra = std::max(a.r, least), rb = std::max(b.r, least), ih = 1.0 / h;
    const double apart = std::abs(ra - rb), across = ra + rb;
    if (apart * ih >= 2.0) return {};
    const double share = 0.5 / (ra * rb);
    Seen s;
    s.mean = share * ih * (kernelTail(apart * ih) - kernelTail(across * ih));
    s.slope = share * ih * ih * ih * (across * kernel(across * ih) - (ra - rb) * kernel(apart * ih)) - s.mean / ra;
    s.byH = -s.mean * ih + share * ih * ih * ih * ih * (apart * apart * kernel(apart * ih) - across * across * kernel(across * ih));
    return s;
}

void findDensity(std::vector<Shell>& shells, double particleMass, std::vector<double>& h, int rounds) {
    for (size_t a = 0; a < shells.size(); ++a) {
        double rho = shells[a].foundRho > 0 ? shells[a].foundRho : shells[a].rho;
        for (int round = 0; round < rounds; ++round) {
            h[a] = kSmoothing * std::cbrt(particleMass / rho);
            rho = 0;
            for (const Shell& b : shells) rho += particleMass * b.count * seen(shells[a], b, h[a]).mean;
        }
        shells[a].foundRho = rho;
    }
}

}  // namespace

void lookAround(std::vector<Shell>& shells, double particleMass) {
    std::vector<double> h(shells.size());
    findDensity(shells, particleMass, h, 12);
    for (Shell& a : shells) {
        const double ha = h[size_t(&a - shells.data())];
        a.surface = 0;
        for (const Shell& b : shells)  // iron only knows the way out of its core
            if (a.material == kSilicate || b.material == kIron)
                a.surface -= particleMass * ha * b.count / b.foundRho * seen(a, b, ha).slope;
    }
}

void restShells(std::vector<Shell>& shells, double particleMass, double soft) {
    const size_t n = shells.size();
    std::vector<double> h(n), push(n), speed(n, 0.0), before(n), force(n);
    findDensity(shells, particleMass, h, 12);
    // They move as the solver would move them, against some friction.
    for (int step = 0; step < 4000; ++step) {
        double pace = 1e30;
        for (size_t a = 0; a < n; ++a) before[a] = shells[a].foundRho;
        findDensity(shells, particleMass, h, 3);
        for (size_t a = 0; a < n; ++a) {
            Shell& s = shells[a];
            const double middle = 0.5 * (before[a] + s.foundRho);  // the work that pressure did on the way here
            s.u = float(s.u + double(gasState(float(middle), s.u).pressure) / (middle * middle) * (s.foundRho - before[a]));
            const GasState g = gasState(float(s.foundRho), s.u);
            double byH = 0;
            for (const Shell& b : shells) byH += particleMass * b.count * seen(s, b, h[a]).byH;
            const double omega = std::clamp(1.0 + h[a] * byH / (3.0 * s.foundRho), 0.2, 4.0);
            push[a] = g.pressure / (omega * s.foundRho * s.foundRho);
            pace = std::min(pace, 0.4 * h[a] / g.soundSpeed);
        }
        double worst = 0, pull = 0;
        for (size_t a = 0; a < n; ++a) {
            force[a] = 0;
            const double ra = shells[a].r;
            if (ra <= 0) continue;
            double weight = 0;
            for (size_t b = 0; b < n; ++b) {
                const double m = particleMass * shells[b].count;
                force[a] -= m * (push[a] * seen(shells[a], shells[b], h[a]).slope + push[b] * seen(shells[a], shells[b], h[b]).slope);
                const double rb = std::max(shells[b].r, 1e-6), far = std::hypot(ra + rb, soft), near = std::hypot(ra - rb, soft);
                weight += m / (2 * ra * rb) * ((far - near) / ra - (ra + rb) / far + (ra - rb) / near);
            }
            force[a] -= weight;
            worst = std::max(worst, std::abs(force[a]));
            pull = std::max(pull, std::abs(weight));
        }
        if (worst < 1e-3 * pull) break;
        for (size_t a = 0; a < n; ++a) {
            speed[a] = 0.98 * (speed[a] + pace * force[a]);
            if (shells[a].r > 0) shells[a].r = std::max(shells[a].r + pace * speed[a], 1e-6);
        }
    }
}

void placeShell(const Shell& s, ParticleInit q, Prng& rng, std::vector<ParticleInit>& out) {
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

}  // namespace theia

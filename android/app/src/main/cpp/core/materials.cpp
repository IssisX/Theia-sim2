#include "core/materials.h"

#include "core/units.h"

namespace theia {
namespace {

Material fromSi(double rho0, double a, double b, double A, double B, double u0, double uiv, double ucv,
                double cv, double cvVapor, double mixSpanK, double meltT0, double meltP0, double meltExp, double scale) {
    const double kDensityKgM3 = units::kDensityKgM3, kPressurePa = units::kPressurePa * scale, kEnergyJkg = units::kEnergyJkg * scale;
    Material m{};
    m.rho0 = float(rho0 / kDensityKgM3);
    m.a = float(a);
    m.b = float(b);
    m.A = float(A / kPressurePa);
    m.B = float(B / kPressurePa);
    m.u0 = float(u0 / kEnergyJkg);
    m.uiv = float(uiv / kEnergyJkg);
    m.ucv = float(ucv / kEnergyJkg);
    m.alpha = 5.0f;
    m.beta = 5.0f;
    m.cv = float(cv / kEnergyJkg);
    m.cvVapor = float(cvVapor / kEnergyJkg);
    m.mixSpanK = float(mixSpanK);
    m.meltT0 = float(meltT0);
    m.meltP0 = float(meltP0 / kPressurePa);
    m.meltExp = float(meltExp);
    return m;
}

MaterialSet build(const units::Unit& unit) {
    MaterialSet s;
    const double scale = unit.energy();
    // The vapor heat capacities are effective values: they fold in dissociation and ionization,
    // which absorb most of the energy above ~5000 K. Tillotson pressure does not depend on them.
    // Olivine: Marinova et al. (2011), Icarus 211. Melting: peridotite solidus, Monteux et al. (2016).
    s.mat[kSilicate] = fromSi(3500, 0.5, 1.4, 1.31e11, 4.9e10, 5.5e8, 4.5e6, 1.45e7,
                              1200, 1600, 1500, 1661.2, 1.336e9, 1.0 / 7.437, scale);
    // Iron: Benz & Asphaug (1999) / Tillotson (1962). Melting: Simon-Glatzel fit.
    s.mat[kIron] = fromSi(7800, 0.5, 1.5, 1.28e11, 1.05e11, 9.5e6, 2.4e6, 8.67e6,
                          600, 800, 1200, 1811, 2.739e10, 1.0 / 2.38, scale);

    // Cold curve: du = P(rho, u) / rho^2 drho, starting from u = 0 at the reference density.
    for (int m = 0; m < 2; ++m) {
        const Material& mat = s.mat[m];
        double u = 0.0;
        constexpr int kSub = 16;
        const double dEta = double(COLD_MAX - 1.0f) / (COLD_SAMPLES - 1) / kSub;
        double eta = 1.0;
        s.cold[m][0] = 0.0f;
        auto slope = [&](double e, double uu) {
            double rho = e * mat.rho0;
            return evalTillotson(mat, float(rho), float(uu)).pressure / (rho * rho) * mat.rho0;
        };
        for (int i = 1; i < COLD_SAMPLES; ++i) {
            for (int k = 0; k < kSub; ++k) {
                double k1 = slope(eta, u);
                double k2 = slope(eta + 0.5 * dEta, u + 0.5 * dEta * k1);
                u += dEta * k2;
                eta += dEta;
            }
            s.cold[m][i] = float(u);
        }
    }
    return s;
}

}  // namespace

float MaterialSet::coldEnergy(int m, float rho) const {
    float x = (rho / mat[m].rho0 - 1.0f) / (COLD_MAX - 1.0f) * float(COLD_SAMPLES - 1);
    if (x <= 0.0f) return 0.0f;
    int i = std::min(int(x), COLD_SAMPLES - 2);
    float f = x - float(i);
    return cold[m][i] + (cold[m][i + 1] - cold[m][i]) * f;
}

const MaterialSet& materials(bool small) {
    static const MaterialSet usual = build({}), inSmall = build({units::kSmallLength});
    return small ? inSmall : usual;
}

}  // namespace theia

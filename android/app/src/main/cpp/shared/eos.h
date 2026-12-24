// Tillotson equation of state, temperature and phase model.
//
// This header is compiled twice: as GLSL by glslc (GPU solver) and as C++20 (initial
// conditions, analysis, unit tests), so both sides evaluate exactly the same physics.
// Everything is in code units (R_earth, M_earth, G = 1) except temperatures, which are kelvin.
#ifndef THEIA_SHARED_EOS_H
#define THEIA_SHARED_EOS_H

#ifdef __cplusplus
#include <algorithm>
#include <cmath>
#include <cstdint>
#define EOS_FN inline
#define EOS_OUT(T) T&
namespace theia {
using std::exp;
using std::max;
using std::min;
using std::pow;
using std::sqrt;
inline float clamp(float x, float lo, float hi) { return min(max(x, lo), hi); }
inline float mix(float a, float b, float t) { return a + (b - a) * t; }
inline float smoothstep(float a, float b, float x) {
    float t = clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
using uint = std::uint32_t;
#else
#define EOS_FN
#define EOS_OUT(T) out T
#endif

#define PHASE_SOLID 0u
#define PHASE_MELT 1u
#define PHASE_MIXED 2u          // liquid + vapor inside the vaporization dome
#define PHASE_VAPOR 3u
#define PHASE_SUPERCRITICAL 4u  // hotter than the critical point, still dense

// Cold-curve lookup: u_cold(rho / rho0) sampled uniformly on [1, COLD_MAX].
#define COLD_SAMPLES 256
#define COLD_MAX 5.0f

struct Material {
    float rho0, a, b, A;
    float B, u0, uiv, ucv;
    float alpha, beta, cv, cvVapor;
    float mixSpanK;    // temperature rise across the vaporization dome
    float meltT0;      // Simon-Glatzel melting curve: T = meltT0 * (1 + P / meltP0)^meltExp
    float meltP0;
    float meltExp;
};

struct EosResult {
    float pressure;
    float soundSpeed;
};

// Pressure and adiabatic sound speed. Tension is not supported (P >= 0): molten and
// shock-damaged rock has no tensile strength on planetary scales.
EOS_FN EosResult evalTillotson(Material m, float rho, float u) {
    float eta = rho / m.rho0;
    float mu = eta - 1.0f;
    float denom = u / (m.u0 * eta * eta) + 1.0f;
    float inv = 1.0f / denom;

    // Condensed form and its exact partial derivatives.
    float g = m.a + m.b * inv;
    float pc = g * rho * u + m.A * mu + m.B * mu * mu;
    float x = u / (m.u0 * eta * eta);
    float dgdrho = m.b * inv * inv * 2.0f * x / rho;
    float dgdu = -m.b * inv * inv / (m.u0 * eta * eta);
    float pcRho = g * u + dgdrho * rho * u + (m.A + 2.0f * m.B * mu) / m.rho0;
    float pcU = g * rho + dgdu * rho * u;

    float p = pc;
    float pRho = pcRho;
    float pU = pcU;

    if (rho < m.rho0 && u > m.uiv) {
        // Expanded form.
        float z = 1.0f / eta - 1.0f;
        float ea = exp(-min(m.alpha * z * z, 60.0f));
        float eb = exp(-min(m.beta * z, 60.0f));
        float hot = m.b * rho * u * inv + m.A * mu * eb;
        float pe = m.a * rho * u + hot * ea;
        float dz = -m.rho0 / (rho * rho);
        float hotRho = m.b * u * inv + rho * u * dgdrho +
                       (m.A / m.rho0) * eb - m.A * mu * eb * m.beta * dz;
        float peRho = m.a * u + (hotRho - hot * 2.0f * m.alpha * z * dz) * ea;
        float peU = m.a * rho + (m.b * rho * inv + rho * u * dgdu) * ea;
        float w = clamp((u - m.uiv) / (m.ucv - m.uiv), 0.0f, 1.0f);
        float dw = (w < 1.0f) ? 1.0f / (m.ucv - m.uiv) : 0.0f;
        p = mix(pc, pe, w);
        pRho = mix(pcRho, peRho, w);
        pU = mix(pcU, peU, w) + dw * (pe - pc);
    }

    p = max(p, 0.0f);
    float c2 = pRho + max(p, 0.0f) * pU / (rho * rho);
    // Floors: condensed matter never falls below a fraction of its bulk sound speed, and
    // vapor never below its ideal-gas value, so the CFL condition stays meaningful.
    float bulk = m.A / m.rho0;
    // Where the last liquid boils off, the condensed form's tension ends within a hair of energy. In thin matter that
    // slope alone passed for sound at 100 km/s and more, and a single such particle held up everyone's step.
    if (rho < m.rho0) c2 = min(c2, bulk + (m.a + m.b) * (1.0f + m.a + m.b) * u);
    float floorC2 = max(m.a * (1.0f + m.a) * u, bulk * (rho > 0.8f * m.rho0 ? 0.25f : 0.0025f));
    EosResult r;
    r.pressure = p;
    r.soundSpeed = sqrt(max(c2, floorC2));
    return r;
}

// Temperature from thermal energy (u minus the cold-compression energy). Below the
// reference density the vaporization dome absorbs latent heat between uiv and ucv.
EOS_FN float temperatureK(Material m, float rho, float uThermal) {
    float uth = max(uThermal, 0.0f);
    float condensed = uth / m.cv;
    if (uth <= m.uiv) return condensed;
    float tIv = m.uiv / m.cv;
    float x = clamp((uth - m.uiv) / (m.ucv - m.uiv), 0.0f, 1.0f);
    float expanded = tIv + x * m.mixSpanK + max(uth - m.ucv, 0.0f) / m.cvVapor;
    float compressed = smoothstep(0.85f, 1.05f, rho / m.rho0);
    return mix(min(expanded, condensed * 4.0f), condensed, compressed);
}

EOS_FN float meltingK(Material m, float pressure) {
    return m.meltT0 * pow(1.0f + max(pressure, 0.0f) / m.meltP0, m.meltExp);
}

EOS_FN uint phaseOf(Material m, float rho, float uThermal, float tempK, float pressure) {
    bool expanded = rho < 0.9f * m.rho0;
    if (expanded && uThermal >= m.ucv) return PHASE_VAPOR;
    if (expanded && uThermal > m.uiv) return PHASE_MIXED;
    if (tempK > 1.9f * m.uiv / m.cv && tempK > meltingK(m, pressure)) return PHASE_SUPERCRITICAL;
    return tempK >= meltingK(m, pressure) ? PHASE_MELT : PHASE_SOLID;
}

#ifdef __cplusplus
}  // namespace theia
#endif
#endif

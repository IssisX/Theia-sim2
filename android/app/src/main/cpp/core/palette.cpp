#include "core/palette.h"

namespace theia {
namespace {

// CIE 1931 color matching functions, multi-lobe Gaussian fit (Wyman, Sloan & Shirley 2013).
double lobe(double l, double mu, double s1, double s2) {
    const double t = (l - mu) / (l < mu ? s1 : s2);
    return std::exp(-0.5 * t * t);
}
Vec3d matching(double nm) {
    return {1.056 * lobe(nm, 599.8, 37.9, 31.0) + 0.362 * lobe(nm, 442.0, 16.0, 26.7) - 0.065 * lobe(nm, 501.1, 20.4, 26.2),
            0.821 * lobe(nm, 568.8, 46.9, 40.5) + 0.286 * lobe(nm, 530.9, 16.3, 31.1),
            1.217 * lobe(nm, 437.0, 11.8, 36.0) + 0.681 * lobe(nm, 459.0, 26.0, 13.8)};
}

// Planck radiance integrated against the eye, as XYZ in arbitrary units.
Vec3d blackbodyXyz(double kelvin) {
    Vec3d sum;
    for (double nm = 380; nm <= 780; nm += 5) {
        const double l = nm * 1e-9;
        const double b = 1.0 / (std::pow(l, 5) * (std::exp(0.0143877688 / (l * kelvin)) - 1.0)) * 1e-30;
        sum += matching(nm) * b;
    }
    return sum;
}

Vec4f hex(uint32_t rgb, float w = 1.0f) {
    return {srgbToLinear(float((rgb >> 16) & 255) / 255.0f), srgbToLinear(float((rgb >> 8) & 255) / 255.0f),
            srgbToLinear(float(rgb & 255) / 255.0f), w};
}

struct Stop {
    float at;
    Vec4f color;
};
template <size_t N> Vec4f sample(const std::array<Stop, N>& stops, float x) {
    if (x <= stops[0].at) return stops[0].color;
    for (size_t i = 1; i < N; ++i) {
        if (x > stops[i].at) continue;
        const float f = (x - stops[i - 1].at) / (stops[i].at - stops[i - 1].at);
        const Vec4f &a = stops[i - 1].color, &b = stops[i].color;
        return {mix(a.x, b.x, f), mix(a.y, b.y, f), mix(a.z, b.z, f), mix(a.w, b.w, f)};
    }
    return stops[N - 1].color;
}

Palette build() {
    Palette p;
    const double y0 = blackbodyXyz(3000).y;
    // Real iron does not glow cyan; the tint marks core material while w still follows temperature.
    const std::array<Stop, 6> iron = {{{0, {0.02f, 0.10f, 0.14f, 0.02f}},
                                       {1500, {0.02f, 0.28f, 0.40f, 0.12f}},
                                       {3500, {0.00f, 0.50f, 0.86f, 1.2f}},
                                       {5500, {0.00f, 0.70f, 1.00f, 2.5f}},
                                       {9000, {0.45f, 0.92f, 1.00f, 6.0f}},
                                       {16000, {0.90f, 0.98f, 1.00f, 12.0f}}}};
    const std::array<Stop, 7> velocity = {{{0.00f, hex(0x1F3F6E)},
                                           {0.15f, hex(0x1D6496)},
                                           {0.32f, hex(0x1A9490)},
                                           {0.50f, hex(0x63B85A)},
                                           {0.68f, hex(0xE4C53A)},
                                           {0.85f, hex(0xEC6B23)},
                                           {1.00f, hex(0xFBF1E2)}}};
    // To an eye in space the Sun is white. People know it as gold, so all of the scale is a little redder than it should be.
    const std::array<Stop, 10> gas = {{{0.00f, {0.10f, 0.008f, 0.002f, 0.02f}},  // 1,000 K
                                       {0.16f, {0.90f, 0.070f, 0.008f, 0.38f}},  // 3,000 K
                                       {0.22f, {1.00f, 0.18f, 0.018f, 0.62f}},   // 4,600 K
                                       {0.27f, {1.00f, 0.31f, 0.040f, 0.80f}},   // 6,500 K
                                       {0.33f, {1.00f, 0.47f, 0.105f, 1.00f}},   // 10,000 K
                                       {0.39f, {1.00f, 0.76f, 0.44f, 1.18f}},    // 15,000 K
                                       {0.46f, {0.76f, 0.88f, 1.00f, 1.35f}},    // 24,000 K
                                       {0.57f, {0.40f, 0.64f, 1.00f, 1.7f}},     // 51,000 K
                                       {0.75f, {0.24f, 0.44f, 1.00f, 2.2f}},     // 180,000 K
                                       {1.00f, {0.40f, 0.30f, 1.00f, 3.0f}}}};   // 1,000,000 K
    for (int i = 0; i < RAMP_SAMPLES; ++i) {
        const float x = float(i) / (RAMP_SAMPLES - 1);
        const double kelvin = std::max(500.0, double(x) * RAMP_MAX_KELVIN);
        // The eye sees rock above 4000 K as plain white. Taking the hue of a cooler blackbody spreads
        // red, orange, yellow and white over the whole range that matters here.
        const double hue = kelvin < 1000.0 ? kelvin : 1000.0 + 0.42 * (kelvin - 1000.0);
        const Vec3d c = blackbodyXyz(hue);
        Vec3d rgb{3.2406 * c.x - 1.5372 * c.y - 0.4986 * c.z, -0.9689 * c.x + 1.8758 * c.y + 0.0415 * c.z,
                  0.0557 * c.x - 0.2040 * c.y + 1.0570 * c.z};
        const double peak = std::max({rgb.x, rgb.y, rgb.z, 1e-300});
        // Visible luminance spans ten decades between 1000 K and 10000 K; the exponent compresses
        // that into what an HDR display can carry while keeping dark slag dark.
        const double intensity = std::min(0.62 * std::pow(blackbodyXyz(kelvin).y / y0, 0.27), 14.0);
        p.ramps[size_t(RAMP_BLACKBODY * RAMP_SAMPLES + i)] = {float(std::max(rgb.x / peak, 0.0)),
                                                              float(std::max(rgb.y / peak, 0.0)),
                                                              float(std::max(rgb.z / peak, 0.0)), float(intensity)};
        p.ramps[size_t(RAMP_IRON * RAMP_SAMPLES + i)] = sample(iron, x * RAMP_MAX_KELVIN);
        p.ramps[size_t(RAMP_VELOCITY * RAMP_SAMPLES + i)] = sample(velocity, x);
        p.ramps[size_t(RAMP_GAS * RAMP_SAMPLES + i)] = sample(gas, x);
    }
    p.material = {hex(0xB5562C), hex(0x35BDE6), hex(0xE2B93B), hex(0xEAF4F7)};
    constexpr uint32_t kRocks[] = {0x6E9E4F, 0xC98A7C, 0x3E837C, 0xA9A39A, 0x7E5230, 0xD9D08A};
    for (size_t k = 0; k < std::size(kRocks); ++k) p.others[2 * k] = hex(kRocks[k]), p.others[2 * k + 1] = p.material[2 * (k % 2) + 1];
    p.phase = {hex(0x5F7382), hex(0xE2581F), hex(0xF2B632), hex(0xDDEFF5), hex(0x4FC3D9)};
    p.starlight = {{{1.30f, 0.52f, 0.18f, 1}, {1.17f, 0.79f, 0.40f, 1}, {0.43f, 0.74f, 1.72f, 1}, {0.25f, 0.54f, 2.20f, 55}, {2.40f, 0.16f, 0.42f, 110}}};
    // Of each: its gas, the stars of its disc, those of its bulge, its dark matter.
    constexpr uint32_t kGalaxies[16] = {0x7FE0F2, 0x3F8CFF, 0x9DB4FF, 0x2B2550, 0xFFD36B, 0xFF7A2F, 0xFFB08A, 0x40202E,
                                        0xB8F08A, 0x49B35A, 0xCFEBB0, 0x1D3626, 0xF7B4E8, 0xD658B8, 0xF2C6E6, 0x3A1C36};
    for (size_t k = 0; k < p.galaxies.size(); ++k) p.galaxies[k] = hex(kGalaxies[k]);
    return p;
}

float toneMap(float x) {  // single-channel ACES approximation, for legends only
    return std::clamp(x * (2.51f * x + 0.03f) / (x * (2.43f * x + 0.59f) + 0.14f), 0.0f, 1.0f);
}

}  // namespace

float srgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
float linearToSrgb(float c) { return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f; }

const Palette& palette() {
    static const Palette p = build();
    return p;
}

Vec4f gasColor(double kelvin) {
    const double x = std::log10(std::max(kelvin, double(GAS_DULL)) / GAS_DULL) / GAS_DECADES * (RAMP_SAMPLES - 1);
    return palette().ramps[size_t(RAMP_GAS * RAMP_SAMPLES) + size_t(std::min(x, double(RAMP_SAMPLES - 1)))];
}

uint32_t legendColor(uint32_t viewMode, float x, bool iron) {
    const Palette& p = palette();
    Vec4f c;
    auto at = [&](int row) {
        const float f = std::clamp(x, 0.0f, 1.0f) * (RAMP_SAMPLES - 1);
        return p.ramps[size_t(row * RAMP_SAMPLES + int(f + 0.5f))];
    };
    switch (viewMode) {
        case VIEW_THERMAL: {
            c = at(iron ? RAMP_IRON : RAMP_BLACKBODY);
            c = {toneMap(c.x * c.w), toneMap(c.y * c.w), toneMap(c.z * c.w), 1};
            break;
        }
        case kGasLegend:
            c = at(RAMP_GAS);
            c = {toneMap(c.x * c.w), toneMap(c.y * c.w), toneMap(c.z * c.w), 1};
            break;
        case VIEW_VELOCITY: c = at(RAMP_VELOCITY); break;
        case VIEW_MATERIAL: {
            const size_t k = size_t(std::clamp(int(x * 4.0f), 0, FITS - 1));
            c = k < p.material.size() ? p.material[k] : p.others[k - p.material.size()];
            break;
        }
        case kStarlightLegend: {
            c = p.starlight[size_t(std::clamp(int(x), 0, 4))];
            const float most = std::max({c.x, c.y, c.z});
            c = {c.x / most, c.y / most, c.z / most, 1};
            break;
        }
        case kGalaxyLegend: c = p.galaxies[size_t(std::clamp(int(x), 0, 15))]; break;
        default: c = p.phase[size_t(std::clamp(int(x * 5.0f), 0, 4))]; break;
    }
    auto byte = [](float v) { return uint32_t(std::clamp(linearToSrgb(v), 0.0f, 1.0f) * 255.0f + 0.5f); };
    return 0xFF000000u | byte(c.x) << 16 | byte(c.y) << 8 | byte(c.z);
}

}  // namespace theia

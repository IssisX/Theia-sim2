#include "core/crust.h"

#include <algorithm>
#include <cmath>

namespace theia {
namespace {

constexpr float kSlab = 0.56f;   // Earth radii from the middle of one slab to the next, on Earth
constexpr float kSeam = 0.055f;  // and how wide a seam is
constexpr float kDeep = 0.09f;   // no mark reaches deeper

uint32_t hash(int x, int y, int z, uint32_t seed) {
    uint32_t h = seed ^ (uint32_t(x) * 0x8DA6B343u) ^ (uint32_t(y) * 0xD8163841u) ^ (uint32_t(z) * 0xCB1AB31Fu);
    h = (h ^ (h >> 16)) * 0x7FEB352Du;
    h = (h ^ (h >> 15)) * 0x846CA68Bu;
    return h ^ (h >> 16);
}
float share(uint32_t h, int shift) { return float((h >> shift) & 1023u) / 1023.0f; }
float smoothstep(float lo, float hi, float x) {
    const float t = std::clamp((x - lo) / (hi - lo), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// Soft noise from 0 to 1, three independent ones.
Vec3f noise(const Vec3f& p, uint32_t seed) {
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const float tx = smoothstep(0, 1, p.x - fx), ty = smoothstep(0, 1, p.y - fy), tz = smoothstep(0, 1, p.z - fz);
    Vec3f sum{};
    for (int k = 0; k < 8; ++k) {
        const int x = k & 1, y = (k >> 1) & 1, z = k >> 2;
        const uint32_t h = hash(int(fx) + x, int(fy) + y, int(fz) + z, seed);
        sum += Vec3f{share(h, 0), share(h, 10), share(h, 20)} * ((x ? tx : 1 - tx) * (y ? ty : 1 - ty) * (z ? tz : 1 - tz));
    }
    return sum;
}

// Every slab is what lies nearest to its middle. `edge`: how much farther the next one is, 0 on the seam.
struct Slab {
    float edge;
    uint32_t id;
};
Slab slabAt(const Vec3f& p, uint32_t seed) {
    const int x = int(std::floor(p.x)), y = int(std::floor(p.y)), z = int(std::floor(p.z));
    float first = 1e9f, second = 1e9f;
    uint32_t id = 0;
    // One middle in every cell of a grid. A cell that is farther away than what has been found is skipped.
    static constexpr int kOrder[3] = {0, -1, 1};
    const float fx = p.x - float(x), fy = p.y - float(y), fz = p.z - float(z);
    const float ax[3] = {0, fx * fx, (1 - fx) * (1 - fx)}, ay[3] = {0, fy * fy, (1 - fy) * (1 - fy)},
                az[3] = {0, fz * fz, (1 - fz) * (1 - fz)};
    for (int k = 0; k < 27; ++k) {
        const int a = k % 3, b = k / 3 % 3, c = k / 9;
        if (ax[a] + ay[b] + az[c] >= second) continue;
        const int i = x + kOrder[a], j = y + kOrder[b], l = z + kOrder[c];
        const uint32_t h = hash(i, j, l, seed);
        const Vec3f to = Vec3f{float(i) + share(h, 0), float(j) + share(h, 10), float(l) + share(h, 20)} - p;
        const float d = dot(to, to);
        if (d < first) {
            second = first;
            first = d;
            id = h;
        } else {
            second = std::min(second, d);
        }
    }
    return {std::sqrt(second) - std::sqrt(first), hash(int(id), 0, 0, seed)};
}

}  // namespace

uint8_t crustAt(const Vec3f& p, bool iron, const RoundPlanet& planet) {
    const float r = length(p), surface = float(iron ? planet.coreRadius : planet.radius), spacing = float(planet.spacing);
    const float deep = std::max(kDeep, 1.6f * spacing), depth = surface - r;
    if (r < 1e-6f || depth > deep) return kPlain;
    const float there = 1 - smoothstep(0.5f, 1.0f, depth / deep);

    // The same all the way down. A small planet gets smaller slabs, or it would show only two or three of them.
    const float size = kSlab * std::pow(float(planet.radius), 0.6f);
    const Vec3f at = p * (surface / r / size);
    const Vec3f soft = noise(at * 1.6f, planet.seed + 1);
    const Slab slab = slabAt(at + (soft - Vec3f{0.5f, 0.5f, 0.5f}) * 0.55f, planet.seed);
    // Every slab has its own tone, and its grains differ a little.
    const float grain = share(hash(int(p.x * 4096), int(p.y * 4096), int(p.z * 4096), planet.seed + 2), 0);
    float tone = -1.0f + 1.25f * share(slab.id, 0) + 0.2f * (grain - 0.5f);
    if (iron) {
        tone *= 0.45f;
    } else {
        const float wide = std::max(kSeam, 1.5f * spacing) / size * (0.6f + 0.8f * soft.z);
        const float seam = 1 - smoothstep(0.35f, 1.0f, slab.edge / wide);
        // Some have closed long ago.
        if (seam > 0) tone = std::lerp(tone, 1.0f, seam * smoothstep(0.30f, 0.55f, noise(at * 0.9f, planet.seed + 3).x));
    }
    return uint8_t(std::lround(std::clamp(kPlain + 127.0f * there * std::clamp(tone, -1.0f, 1.0f), 1.0f, 255.0f)));
}

}  // namespace theia

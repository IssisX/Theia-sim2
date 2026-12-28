#include "core/snapshot.h"

#include <bit>

namespace theia {

float halfToFloat(uint32_t h) {
    const uint32_t sign = (h & 0x8000u) << 16;
    const uint32_t exponent = (h >> 10) & 31u, mantissa = h & 1023u;
    if (exponent == 31u) return std::bit_cast<float>(sign | 0x7F800000u | (mantissa << 13));
    if (exponent == 0u) return (sign ? -1.0f : 1.0f) * float(mantissa) * 0x1.0p-24f;
    return std::bit_cast<float>(sign | ((exponent + 112u) << 23) | (mantissa << 13));
}

Vec3f decodePosition(uint32_t w0, uint32_t w1, float rhoScale) {
    const uint32_t u[3] = {w0 & 0x1FFFFFu, (w0 >> 21) | ((w1 & 0x3FFu) << 11), (w1 >> 10) & 0x1FFFFFu};
    const float reach = POS_COMPAND_K(rhoScale);
    auto expand = [reach](uint32_t q) { return POS_COMPAND_A * std::sinh((float(q) / 2097151.0f * 2.0f - 1.0f) * reach); };
    return {expand(u[0]), expand(u[1]), expand(u[2])};
}

void decodeSnapshot(std::span<const uint32_t> words, ParticleFrame& out, float rhoScale) {
    const size_t n = words.size() / SNAPSHOT_WORDS;
    out.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const uint32_t* w = words.data() + i * SNAPSHOT_WORDS;
        out.pos[i] = decodePosition(w[0], w[1], rhoScale);
        out.vel[i] = {halfToFloat(w[2] & 0xFFFFu), halfToFloat(w[2] >> 16), halfToFloat(w[3] & 0xFFFFu)};
        out.u[i] = halfToFloat(w[3] >> 16);
        out.rho[i] = halfToFloat(w[4] & 0xFFFFu) / rhoScale;
    }
}

std::array<float, 6> decodeStress(uint32_t w0, uint32_t w1) {
    const float unit = halfToFloat((w0 >> 30 | w1 >> 20 << 2) << 1) / 511.0f;
    const auto share = [unit](uint32_t w, int at) { return unit * float(int32_t(w << (22 - at)) >> 22); };
    const float xx = share(w0, 0), yy = share(w0, 10);
    return {xx, yy, -xx - yy, share(w0, 20), share(w1, 0), share(w1, 10)};
}

void writeMembership(std::span<uint32_t> words, std::span<const uint8_t> membership) {
    for (size_t i = 0; i < membership.size(); ++i) {
        uint32_t& w = words[i * SNAPSHOT_WORDS + 5];
        w = (w & 0x00FFFFFFu) | (uint32_t(membership[i]) << 24);
    }
}

}  // namespace theia

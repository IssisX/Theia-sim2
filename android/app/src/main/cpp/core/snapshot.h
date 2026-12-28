// CPU side of the packed snapshot format written by sim_snapshot.comp (24 bytes per particle).
#pragma once
#include <array>
#include <span>

#include "core/analysis.h"
#include "shared/gpu_types.h"

namespace theia {

// Words per particle. Moments of small worlds have those of all particles first, then the stress of all.
constexpr uint32_t snapshotWords(bool small) { return SNAPSHOT_WORDS + (small ? STRESS_WORDS : 0u); }

float halfToFloat(uint32_t half);
Vec3f decodePosition(uint32_t w0, uint32_t w1, float rhoScale = 1);

// Particle-id order in, particle-id order out. `rhoScale`: see gpu_types.h.
void decodeSnapshot(std::span<const uint32_t> words, ParticleFrame& out, float rhoScale = 1);

// From the two words of sim_snapstress.comp: xx yy zz yz xz xy.
std::array<float, 6> decodeStress(uint32_t w0, uint32_t w1);

// Stores each particle's clump slot in the spare byte, for highlighting during replay.
void writeMembership(std::span<uint32_t> words, std::span<const uint8_t> membership);

}  // namespace theia

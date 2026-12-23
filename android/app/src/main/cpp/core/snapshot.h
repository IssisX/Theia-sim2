// CPU side of the packed snapshot format written by sim_snapshot.comp (24 bytes per particle).
#pragma once
#include <span>

#include "core/analysis.h"
#include "shared/gpu_types.h"

namespace theia {

float halfToFloat(uint32_t half);
Vec3f decodePosition(uint32_t w0, uint32_t w1);

// Particle-id order in, particle-id order out.
void decodeSnapshot(std::span<const uint32_t> words, ParticleFrame& out);

// Stores each particle's clump slot in the spare byte, for highlighting during replay.
void writeMembership(std::span<uint32_t> words, std::span<const uint8_t> membership);

}  // namespace theia

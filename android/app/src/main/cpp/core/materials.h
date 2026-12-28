#pragma once
#include <array>

#include "shared/eos.h"

namespace theia {

// materialId packs the body and the base material: bit 0 = iron, bit 1 = impactor.
enum MaterialId : uint32_t {
    kTargetMantle = 0,
    kTargetCore = 1,
    kImpactorMantle = 2,
    kImpactorCore = 3,
};
constexpr int kSilicate = 0;
constexpr int kIron = 1;
constexpr float kColdestK = 150.0f;  // the solver keeps all matter above that

struct MaterialSet {
    std::array<Material, 2> mat;                        // indexed by kSilicate / kIron
    std::array<std::array<float, COLD_SAMPLES>, 2> cold; // u_cold on rho/rho0 in [1, COLD_MAX]

    float coldEnergy(int m, float rho) const;
    float energyAt(int m, float rho, float tempK) const { return coldEnergy(m, rho) + mat[m].cv * tempK; }
};

// Built once; immutable afterwards. In the units of small worlds, or in the usual ones.
const MaterialSet& materials(bool small = false);

}  // namespace theia

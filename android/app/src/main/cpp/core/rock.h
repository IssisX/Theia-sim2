// The measured rock and iron of shared/rock.h on the CPU.
#pragma once
#include <vector>

#include "shared/rock.h"

namespace theia {

constexpr size_t kRockTableVec4s = 2 * size_t(ROCK_CELLS);  // silicate, then iron

RockState rockStateOf(int material, float rho, float u);
// The energy at which matter of this density has this temperature.
float rockEnergyAt(int material, float rho, double tempK);

}  // namespace theia

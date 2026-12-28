// The measured rock and iron of shared/rock.h on the CPU, and the table itself.
//
// Rock is forsterite (Stewart et al. 2019, doi 10.5281/zenodo.3478631), iron is Fe85Si15, as light as the one in Earth's
// core (Stewart 2020, doi 10.5281/zenodo.3866550). Both are equations of state of the ANEOS kind, fitted to experiments
// up to the pressures and temperatures of giant impacts. tools/make_rock.py turns them into rock.bin.
#pragma once
#include <span>

#include "shared/rock.h"

namespace theia {

// As the GPU gets it: ROCK_CELLS entries of silicate, then of iron, each four half floats in two words.
std::span<const uint32_t> rockWords();

RockState rockStateOf(int material, float rho, float u);
// The energy at which matter of this density has this temperature.
float rockEnergyAt(int material, float rho, double tempK);

}  // namespace theia

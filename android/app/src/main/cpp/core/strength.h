// How solid rock holds its shape, after Collins, Melosh & Ivanov (2004), doi:10.1111/j.1945-5100.2004.tb00337.x, with the
// numbers for rock of Denton et al. (2026), doi:10.3847/2041-8213/ae91e9. Iron, melt and loose matter hold nothing here.
#pragma once
#include "core/units.h"

namespace theia {

// In code units.
struct RockStrength {
    float shearModulus;
    float strongest;                         // what whole rock bears under any pressure
    float frictionWhole = 2.0f, frictionBroken = 0.8f;
    float softens = 1.2f;                    // on the way to its melting point
    float breaksLater, breaksLaterFrom;      // strain that breaks it: that much more per pressure, from this pressure on
};

constexpr RockStrength rockStrength(const units::Unit& unit) {
    const double pressure = units::kPressurePa * unit.energy();
    return {.shearModulus = float(4.4e10 / pressure), .strongest = float(3.5e9 / pressure),
            .breaksLater = float(1e-11 * pressure), .breaksLaterFrom = float(3e8 / pressure)};
}

}  // namespace theia

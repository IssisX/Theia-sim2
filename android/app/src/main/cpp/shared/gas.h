// What stars are made of: a hot gas and the light that is caught in it. One formula for all densities, compiled twice like
// eos.h, as GLSL for the solver and as C++.
//
// Everything here is in the units of stars, see units::kStarLength, but temperatures are in millions of kelvin.
//   u = 3/2 R T + a T^4 / rho        P = R rho T + a T^4 / 3
// R belongs to fully ionized gas of the Sun's mix, 0.6 proton masses per free particle. The light's part, a T^4, is next to
// nothing inside the Sun. In a star a hundred times as heavy, and wherever streams of gas crash into each other near a
// black hole, it is most of the pressure, and it keeps shocked gas at millions instead of billions of kelvin.
#ifndef THEIA_SHARED_GAS_H
#define THEIA_SHARED_GAS_H

#include "eos.h"

#ifdef __cplusplus
namespace theia {
using std::log;
#endif

#define GAS_R 1.857469e-2f      // per million kelvin
#define GAS_LIGHT 4.391150e-8f  // a, per (million kelvin)^4
// Streams that are pulled long would cool to nothing. In a real one the hydrogen starts to recombine at some thousand
// kelvin, and that holds the temperature there for a long time: it gives as much heat as there is at 60,000 kelvin.
#define GAS_COLDEST 0.004f

struct GasState {
    float temperature;  // million kelvin
    float pressure;
    float soundSpeed;
};

EOS_FN float gasEnergy(float rho, float temperature) {
    float t2 = temperature * temperature;
    return 1.5f * GAS_R * temperature + GAS_LIGHT / rho * t2 * t2;
}

EOS_FN GasState gasState(float rho, float u) {
    float a = 1.5f * GAS_R, b = GAS_LIGHT / rho;
    // Each part alone would need this temperature, so the lower of the two is above the true one. From there Newton's
    // steps only go down, and four of them reach the end of the float's digits.
    float t = min(u / a, sqrt(sqrt(u / b)));
    for (int i = 0; i < 4; ++i) {
        float t3 = t * t * t;
        t -= (a * t + b * t3 * t - u) / (a + 4.0f * b * t3);
    }
    float gas = GAS_R * rho * t, t2 = t * t, light = GAS_LIGHT / 3.0f * t2 * t2;
    GasState s;
    s.temperature = t;
    s.pressure = gas + light;
    // How much the pressure grows when both are squeezed together: 5/3 for gas alone, 4/3 for light alone.
    float share = gas / s.pressure, rest = 4.0f - 3.0f * share;
    float stiff = share + 2.0f / 3.0f * rest * rest / (8.0f - 7.0f * share);
    s.soundSpeed = sqrt(stiff * s.pressure / rho);
    return s;
}

// Entropy, over R. Gas that is squeezed or spreads out keeps it. Only a shock raises that, and never does it fall again.
EOS_FN float gasEntropy(float rho, float temperature) {
    return 1.5f * log(temperature) - log(rho) + 4.0f / 3.0f * GAS_LIGHT / GAS_R * temperature * temperature * temperature / rho;
}

#ifdef __cplusplus
}  // namespace theia
#endif
#endif

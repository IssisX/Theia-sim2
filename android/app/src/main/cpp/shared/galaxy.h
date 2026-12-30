// What the gas between the stars of a galaxy does, compiled twice like eos.h, as GLSL for the solver and as C++.
//
// In units of their own, see units::kGalaxyLength: 10,000 parsecs, 11.2 million years, 1.78 trillion suns, 874 km/s. A density of
// one is about 54 atoms in a cubic centimeter.
//
// Gas that gets squeezed or crashes shines its heat away within some hundred thousand years, and starlight keeps it from getting
// colder. So all of it stays at about 10,000 kelvin. Where it is dense, new stars stir it up from inside, by their light and as
// they blow up. That holds clouds apart that would else fall together to a point:
//   P = c^2 rho (1 + rho / GALAXY_STIRRED)
#ifndef THEIA_SHARED_GALAXY_H
#define THEIA_SHARED_GALAXY_H

#include "eos.h"

#ifdef __cplusplus
namespace theia {
using std::exp2;
using std::log2;
#endif

// A particle's material: its part, then two bits for the galaxy that it was made in.
#define GALAXY_GAS 0u
#define GALAXY_DISC 1u
#define GALAXY_BULGE 2u
#define GALAXY_DARK 3u
#define GALAXY_WHICH 2  // the bits before that

#define GALAXY_SOUND 1.25862e-2f    // 11 km/s
#define GALAXY_STIRRED 0.02f        // the density from which on that counts more than warmth
#define GALAXY_WARMTH (1.5f * GALAXY_SOUND * GALAXY_SOUND)

EOS_FN float galaxyPressure(float rho) { return GALAXY_SOUND * GALAXY_SOUND * rho * (1.0f + rho / GALAXY_STIRRED); }
EOS_FN float galaxySoundSpeed(float rho) { return GALAXY_SOUND * sqrt(1.0f + 2.0f * rho / GALAXY_STIRRED); }
// Per mass, with what stirs it.
EOS_FN float galaxyEnergy(float rho) { return GALAXY_WARMTH + GALAXY_SOUND * GALAXY_SOUND * rho / GALAXY_STIRRED; }


// Stars are born where gas is dense: a fiftieth of it in the time in which it would fall together. As a share of its mass per code
// time. The gas stays gas: what is born counts as light alone.
EOS_FN float galaxyBirths(float rho) { return 0.0369f * sqrt(rho) * smoothstep(0.002f, 0.02f, rho); }
#define GALAXY_BLUE 9.0f  // code time that hot stars burn: 100 million years
#define GALAXY_RED 0.9f   // and the ones that light up the gas around them
// Their light in a particle of gas, in 16 bits: what was born lately as a share of its mass, by the logarithm. The lower eight:
// hot blue stars. The upper eight: only the youngest, which make the gas around them glow red.
EOS_FN uint shineBits(float s) { return uint(clamp((log2(max(s, 1e-9f)) + 20.0f) * 12.75f, 1.0f, 255.0f) + 0.5f); }
EOS_FN uint packShine(float blue, float red) { return shineBits(blue) | shineBits(red) << 8; }
EOS_FN float shineOf(uint bits) { return exp2(float(bits & 255u) / 12.75f - 20.0f); }
// As if they had been born at the same pace forever.
EOS_FN uint calmShine(float rho) { return packShine(galaxyBirths(rho) * GALAXY_BLUE, galaxyBirths(rho) * GALAXY_RED); }

#define GALAXY_HOMES 8.0f  // lengths of the disc, as far out as it is told where a particle was at first

// Steps between two looks at gravity cover this share of the time in which a pull moves something by how soft it is.
#define GALAXY_PACE 0.7f

#ifdef __cplusplus
}  // namespace theia
#endif
#endif

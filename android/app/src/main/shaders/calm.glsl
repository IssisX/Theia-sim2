// Whether the gas of a star is still what it was at first. No matter how it is squeezed or drawn out, it keeps its entropy. A shock
// raises that by one or more, and it stays so: such gas is calm no more, even if it cools down or comes back to its place.
#include "gas.h"
// `was`: the second word of its home.
float unshocked(RenderParticle p, uint was) {
    float h = p.posH.w, rho = fr.replay.z * pow(fr.replay.w / h, 3.0);
    // What one sees of its heat, turned back, see seenHeat() in publish_gas.glsl.
    float million = unpackHalf2x16(p.attr.x).x * 1e-3 * pow(0.75 * fr.gas.x * rho * h + 0.5, 0.25);
    return 1.0 - smoothstep(0.2, 0.6, gasEntropy(rho, million) - HOME_ENTROPY_FROM - HOME_ENTROPY / 65535.0 * float(was >> 16));
}

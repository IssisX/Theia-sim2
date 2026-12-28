// Where a particle lies in the order of the tree. Particles that follow each other there have to make round groups: long
// thin ones have several times as many neighbors. So all three axes have to be divided alike everywhere, while worlds
// drift tens of radii apart and what they throw out flies on for hundreds. Hence stretches without matter are left out.
// scratch[0, AXIS_BINS): length of the bins before within its run of AXIS_RUN bins, for x, y and z.
// scratch[AXIS_BINS, + AXIS_BINS / AXIS_RUN]: length of the runs before, and at the end of all.
#define SCRATCH_BITS
#include "sim_common.glsl"
const uint AXIS_RUN = 64u;
const float AXIS_FULL = 0.002;  // of all particles on an Earth radius of an axis: from there on it counts with its full length

// In bins, compressed so that ejecta hundreds of radii away still find a place.
vec3 onAxes(vec3 p) {
    vec3 w = sign(p) * asinh(min(abs(p), 900.0) * 2.0) / 8.2;  // asinh(1800) = 8.19. Far below zero it would lose its precision
    return clamp((w * 0.5 + 0.5) * float(AXIS_BINS), 0.0, float(AXIS_BINS) - 1e-3);
}

float edgeOf(uint bin) { return 0.5 * sinh((float(bin) * (2.0 / float(AXIS_BINS)) - 1.0) * 8.2); }

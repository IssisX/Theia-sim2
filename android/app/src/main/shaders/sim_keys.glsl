// 30-bit Hilbert keys, see sim_axes.glsl. Of galaxies: 28 bits, behind the sort of the particle.
#define SCRATCH_ACCESS readonly
#include "sim_axes.glsl"
layout(local_size_x = 64) in;
layout(std430, set = 1, binding = 0) writeonly buffer KeysOut { uint sortKeys[]; };
layout(std430, set = 1, binding = 1) writeonly buffer ValsOut { uint sortVals[]; };

uint spread(uint v) {
    v = (v | (v << 16)) & 0x030000FFu;
    v = (v | (v << 8)) & 0x0300F00Fu;
    v = (v | (v << 4)) & 0x030C30C3u;
    v = (v | (v << 2)) & 0x09249249u;
    return v;
}

// Skilling's transpose form of the 3D Hilbert curve.
uint hilbert(uvec3 x) {
    for (uint q = 1u << 9; q > 1u; q >>= 1) {
        uint p = q - 1u;
        if ((x.x & q) != 0u) x.x ^= p;
        if ((x.y & q) != 0u) x.x ^= p;
        else { uint t = (x.x ^ x.y) & p; x.x ^= t; x.y ^= t; }
        if ((x.z & q) != 0u) x.x ^= p;
        else { uint t = (x.x ^ x.z) & p; x.x ^= t; x.z ^= t; }
    }
    x.y ^= x.x;
    x.z ^= x.y;
    uint t = 0u;
    for (uint q = 1u << 9; q > 1u; q >>= 1)
        if ((x.z & q) != 0u) t ^= q - 1u;
    x ^= t;
    return (spread(x.x) << 2) | (spread(x.y) << 1) | spread(x.z);
}

// How far the bins before these reach, axis by axis.
vec3 before(uvec3 bin) {
    uvec3 run = AXIS_BINS + bin / AXIS_RUN;
    vec3 all = uintBitsToFloat(uvec3(scratch[run.x].x, scratch[run.y].y, scratch[run.z].z));
    bvec3 inside = lessThan(bin, uvec3(AXIS_BINS));  // past the last one there is no run any more, only the end
    bin = min(bin, uvec3(AXIS_BINS - 1u));
    return all + mix(vec3(0.0), uintBitsToFloat(uvec3(scratch[bin.x].x, scratch[bin.y].y, scratch[bin.z].z)), inside);
}

void main() {
    uint i = gl_GlobalInvocationID.x;
    if (i >= cfg.n) return;
    vec3 w = onAxes(pos[i].xyz);
    uvec3 bin = uvec3(w);
    vec3 end = uintBitsToFloat(scratch[AXIS_ROWS - 1u].xyz);
    vec3 at = mix(before(bin), before(bin + 1u), fract(w)) / max(end.x, max(end.y, end.z));
    uvec3 q = uvec3(clamp(at * 1024.0, 0.0, 1023.0));
    // What a hole has swallowed goes behind everything else.
#ifdef GALAXIES
    uint part = meta[i].y & 3u;
    sortKeys[i] = hilbert(q) >> 2 | (part == GALAXY_DARK ? 2u : min(part, 1u)) << 28;
#else
    sortKeys[i] = pos[i].w == 0.0 ? 0x3FFFFFFFu : min(hilbert(q), 0x3FFFFFFEu);
#endif
    sortVals[i] = i;
}

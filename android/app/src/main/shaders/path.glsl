// The way of every particle through the last two cycles, see sim_path.comp.
layout(std430, set = 1, binding = 0) readonly buffer PathBlock { vec4 path[]; };

// A cubic through two moments, positions and velocities given.
vec3 between(uint o, float t, out vec3 v) {
    vec4 pa = path[o], pb = path[o + 2u];
    vec3 va = path[o + 1u].xyz, vb = path[o + 3u].xyz;
    float t2 = t * t, t3 = t2 * t;
    v = mix(va, vb, t);
    return (2.0 * t3 - 3.0 * t2 + 1.0) * pa.xyz + (3.0 * t2 - 2.0 * t3) * pb.xyz +
           pb.w * ((t3 - 2.0 * t2 + t) * va + (t3 - t2) * vb);
}

// Where a particle is at the shown moment, and how fast.
vec3 pathOf(uint i, out vec3 v) {
    uint o = PATH_VEC4S * i;
    return fr.range.w < 1.0 ? between(o, fr.range.w, v) : between(o + 2u, fr.range.w - 1.0, v);
}

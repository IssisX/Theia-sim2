// Light of the hot matter around, needs particle.glsl. `share`: how much a ball is part of a body with the normal `n`.
#ifndef LAMP_BINDING
#define LAMP_BINDING 5
#endif
layout(std430, set = 0, binding = LAMP_BINDING) readonly buffer LampBlock { int lamp[]; };
vec3 lampsAt(vec3 p, vec3 n, float share) {
    vec3 sum = vec3(0.0);
    uint count = uint(lamp[0]);
    for (uint k = 0u; k < count; ++k) {
        uint q = LAMP_HEAD + k * LAMP_WORDS;
        vec3 to = intBitsToFloat(ivec3(lamp[q], lamp[q + 1u], lamp[q + 2u])) - p;
        float d2 = dot(to, to);
        float facing = mix(0.35, max(dot(n, to) * inversesqrt(max(d2, 1e-6)) - 0.08, 0.0), share);
        sum += intBitsToFloat(ivec3(lamp[q + 4u], lamp[q + 5u], lamp[q + 6u])) * (facing / (d2 + 0.25 * LAMP_CELL * LAMP_CELL));
    }
    return sum * fr.lamps.x;
}

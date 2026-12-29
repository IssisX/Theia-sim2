#version 460
// All of the picture, and what of the boiling of stars is the same everywhere in it.
#include "render_common.glsl"
layout(location = 0) flat out vec4 vNow;
layout(location = 1) flat out vec4 vNext;

void main() {
    float at[2], share[2];
    vec3 from[2];
    for (int k = 0; k < 2; ++k) {
        float age = fr.space.y / GRAIN_LIFE + 0.5 * float(k), turn = floor(age);
        share[k] = 1.0 - abs(2.0 * (age - turn) - 1.0);
        from[k] = fract(vec3(0.381, 0.619, 0.237) * mod(turn, float(GRAIN_TURNS)) + 0.5 * float(k));
    }
    float all_ = (1.0 - 0.8 * fr.space.w) / sqrt(share[0] * share[0] + share[1] * share[1]);  // two patterns at once have less contrast than one
    vNow = vec4(from[0], share[0] * all_);
    vNext = vec4(from[1], share[1] * all_);
    gl_Position = vec4(vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2) * 2.0 - 1.0, 0.0, 1.0);
}

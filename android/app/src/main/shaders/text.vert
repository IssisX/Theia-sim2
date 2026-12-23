#version 460
#include "render_common.glsl"
layout(std430, set = 2, binding = 0) readonly buffer GlyphBlock { Glyph glyph[]; };
layout(location = 0) out vec2 vUv;
layout(location = 1) flat out vec4 vColor;
layout(location = 2) flat out vec2 vHalo;
void main() {
    Glyph g = glyph[gl_VertexIndex / 6];
    const vec2 q[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(0, 1), vec2(1, 0), vec2(1, 1));
    vec2 c = q[gl_VertexIndex % 6];
    vUv = mix(g.uv.xy, g.uv.zw, c);
    vColor = g.color;
    vHalo = g.halo.xy;
    gl_Position = vec4((g.rect.xy + g.rect.zw * c) / fr.output_.xy * 2.0 - 1.0, 0.0, 1.0);
}

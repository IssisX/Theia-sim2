#version 460
// What the sun sees of the listed particles: discs through their centers.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };
layout(location = 0) out vec2 vUv;

void main() {
    RenderParticle p = part[visible[uint(gl_VertexIndex) >> 2]];
    vUv = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    float r = ballRadius(unpackHalf2x16(p.attr.y).x, (p.attr.z & 1u) != 0u);
    vec3 d = p.posH.xyz - fr.planet.xyz;
    vec2 at = vec2(dot(d, fr.sunRight.xyz), dot(d, fr.sunUp.xyz)) + vUv * r;
    gl_Position = vec4(at / SHADOW_HALF, clamp(0.5 + 0.5 * dot(d, fr.sun.xyz) / SHADOW_DEPTH, 0.0, 1.0), 1.0);
}

#version 460
// The middle of a particle of gas that is so thick that what is behind it cannot be seen: a square as large as fits in there. It leaves
// nothing but its depth, and all that is behind that is not worked out. A little farther away than the particle itself, which must not
// hide itself.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 2) readonly buffer OrderBlock { uint order[]; };
#include "fit.glsl"
#include "gas.glsl"
layout(std430, set = 0, binding = 4) readonly buffer SplatBlock { Splat splat[]; };
layout(push_constant) uniform Pass { vec4 place; uint before; } pc;

void main() {
    uint id = order[uint(gl_VertexIndex) >> 2];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    Splat s = splat[id];
    if (s.size <= 0.0 || s.tau <= 8.0) {
        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
        return;
    }
    vec2 off = (s.arms.xy * corner.x + s.arms.zw * corner.y) * (sqrt(0.5) * coreReach(s.tau) / quadReach(s.tau));
    gl_Position = fr.viewProj * vec4(s.at + fr.camRight.xyz * off.x + fr.camUp.xyz * off.y, 1.0);
    gl_Position.xy = gl_Position.xy * pc.place.xy + gl_Position.w * pc.place.zw;
    gl_Position.z = max(nearness(dot(part[id].posH.xyz - fr.camPos.xyz, fr.camForward.xyz)) - 2.0 / 65535.0, 0.0) * gl_Position.w;
}

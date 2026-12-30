#version 460
// Gas of stars that has spread out far. It is calculated with particles, and each of them is a cloud. What is seen of that are the same few
// sparks all the time. They lie where it is, and move apart as it spreads. However thin the gas is, they stay as sharp as the picture and as
// bright. gas_order.comp works out how each particle is seen.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 2) readonly buffer OrderBlock { uint order[]; };
#include "fit.glsl"
#include "gas.glsl"
layout(std430, set = 0, binding = 4) readonly buffer SplatBlock { Splat splat[]; };

layout(location = 0) out vec2 vAt;          // from its middle: along its way and across, in dots
layout(location = 1) flat out vec4 vLight;  // and its radius in dots
layout(location = 2) flat out vec3 vWay;    // how many dots its middle goes to each side, view depth, and how much of it is a spark
layout(location = 3) out vec2 vShade;       // see gas.vert

float chance(inout uint dice) {
    dice = hashId(dice + 0x9E3779B9u);
    return float(dice >> 8) / 16777216.0;
}

void main() {
    uint entry = order[uint(gl_VertexIndex) >> 2], id = entry - fr.mode.z, dice = id * EMBERS + uint(gl_InstanceIndex);
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    Splat s = splat[entry];
    vec3 rel = part[id].posH.xyz - fr.camPos.xyz;
    float z = dot(rel, fr.camForward.xyz), dot_ = dotAt(z);

    // Somewhere in its cloud.
    float up = 2.0 * chance(dice) - 1.0, turn = 6.2831853 * chance(dice), far = part[id].posH.w * pow(chance(dice), 0.45);
    vec3 off = far * vec3(sqrt(1.0 - up * up) * vec2(cos(turn), sin(turn)), up);
    vec2 aside = vec2(dot(off, fr.camRight.xyz), dot(off, fr.camUp.xyz)) / dot_, along = sparkWay(part[id], rel, z).xy;
    vec2 from = vec2(dot(aside, along), dot(aside, vec2(-along.y, along.x)));

    // Most are faint and fine. A few are far brighter, as in any swarm of lights. The dim ones are redder.
    float own = chance(dice), much = 0.30 / (0.05 + own), size = s.size * mix(0.7, 1.9, own < 0.5 ? pow(1.0 - 2.0 * own, 4.0) : 0.0);
    vec3 light = s.light;
    if (fr.mode.x == VIEW_THERMAL) light *= much < 1.0 ? pow(vec3(much), vec3(0.35, 1.2, 2.3)) : vec3(much);
    float goes = s.tau * mix(0.35, 1.3, chance(dice)), left = clamp(fit[MAX_STARS * STAR_VECS].x - float(gl_InstanceIndex), 0.0, 1.0);

    vAt = corner * (vec2(goes, 0.0) + size + 1.0);
    vLight = vec4(light, size);
    vWay = vec3(goes, z, uintBitsToFloat(s.calm) * left);
    vec2 to = from + vAt, there = s.arms.xy * to.x + s.arms.zw * to.y;
    vShade = s.shade + there * s.shadeOf;
    gl_Position = fr.viewProj * vec4(s.at + fr.camRight.xyz * there.x + fr.camUp.xyz * there.y, 1.0);
    gl_Position.z = nearness(z) * gl_Position.w;
}

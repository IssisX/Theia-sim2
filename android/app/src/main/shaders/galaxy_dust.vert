#version 460
// The dust in one particle of gas, as a few smaller clouds of uneven weight, see galaxy_dust.glsl.
#include "particle.glsl"
#include "galaxy.h"
#include "galaxy_night.glsl"
#include "galaxy_point.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(location = 0) out flat vec4 vDust;  // how much in the middle, how far away, which galaxy, size
const uint CLOUDS = GALAXY_CLOUDS;
const float BLOWN_AWAY = 0.25;    // new stars do that to it where so much of the gas became some within a hundred million years
const float DUST_OPAQUE = 900.0;  // per mass and area: 20 suns of gas on a square parsec hide two thirds of what is behind them

void main() {
    uint i = gl_VertexIndex / CLOUDS, k = gl_VertexIndex % CLOUDS;
    RenderParticle p = part[i];
    uint bits = hashId(i * CLOUDS + k), again = hashId(bits ^ 0x9E3779B9u);
    vec3 a = vec3(bits & 1023u, (bits >> 10) & 1023u, (bits >> 20) & 1023u) / 1023.0;
    vec2 b = vec2(again & 0xFFFFu, again >> 16) / 65535.0;
    float h = p.posH.w, up = 2.0 * a.x - 1.0, turn = 6.2831853 * a.y;
    vec3 at = p.posH.xyz + vec3(sqrt(max(1.0 - up * up, 0.0)) * vec2(cos(turn), sin(turn)), up) * (0.75 * h * pow(a.z, 0.4));
    uint which = (p.attr.z >> GALAXY_WHICH) & 3u;
    float z = dot(at - fr.camPos.xyz, fr.camForward.xyz), high = float(fr.sorts.w);
    float dots = 0.5 * fr.camPos.w * high / max(z, 1e-6), wide = max(mix(0.35, 0.75, b.x) * h * dots, 1.4);
    // Farther out there is less of it in the gas, and thin gas holds hardly any.
    float out_ = float(p.attr.y >> 16) / 65535.0 * GALAXY_HOMES, rho = fr.sortMass.x * pow(fr.replay.w / h, 3.0);
    float much = DUST_OPAQUE * fr.sortMass.x / float(CLOUDS) * dots * dots * (0.3 + 1.4 * b.y) * exp(-0.35 * out_) * smoothstep(3e-4, 6e-3, rho);
    float born = shineOf(p.attr.y) / BLOWN_AWAY;
    much *= exp(-born * born) * farEnough(at - fr.camPos.xyz);
    vDust = vec4(much * 3.0 / (3.1415927 * wide * wide), z - dot(fr.galaxy[which & 1u].xyz - fr.camPos.xyz, fr.camForward.xyz), float(which & 1u), 0.0);
    gl_PointSize = pointOf(min(2.0 * wide, 64.0));
    gl_Position = z > fr.range.x && much > 0.0 ? fr.viewProj * vec4(at, 1.0) : vec4(2.0, 2.0, 0.5, 1.0);
}

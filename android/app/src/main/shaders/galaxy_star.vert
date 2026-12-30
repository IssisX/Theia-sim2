#version 460
// One star of a particle of a galaxy, as galaxy_stars.comp has listed it: a point as sharp as the display can show it.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };
layout(std430, set = 0, binding = 4) readonly buffer StarBlock { uint star[]; };
#include "look.glsl"
#include "galaxy_light.glsl"
#include "galaxy_dust.glsl"
#include "galaxy_point.glsl"
layout(location = 0) out flat vec4 vLight;  // of the middle of the point, and how fast it fades from there, per square of a dot
layout(location = 1) out flat float vSize;

vec3 light(int of_) { return fr.phaseColor[of_].rgb; }

uvec3 mixed(uvec3 v) {  // three numbers with nothing in common any more (pcg3d by Jarzynski and Olano)
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}

void main() {
    uint entry = star[gl_VertexIndex], i = entry & ((1u << STAR_BITS) - 1u), k = entry >> STAR_BITS;
    RenderParticle p = part[i];
    bool glows = k >= GLOWING;  // gas around newborn stars
    if (glows) k -= GLOWING;
    vec2 shown = unpackHalf2x16(p.attr.w), more = unpackHalf2x16(p.attr.x);
    uint part_ = partOf(p);
    uvec3 bits = mixed(uvec3(i, k, glows ? 5u : 3u));
    vec3 a = vec3(bits & 0xFFFFu) / 65535.0, b = vec3(bits >> 16) / 65535.0;

    // Spread about the particle so that no gap is left to its neighbors. Newborn stars are still where their cloud is.
    float up = 2.0 * a.x - 1.0, turn = 6.2831853 * a.y, wide = part_ == GALAXY_GAS ? (glows ? 0.28 : 0.42) : part_ == GALAXY_DARK ? 0.0 : 0.95;
    vec3 at = p.posH.xyz + vec3(sqrt(max(1.0 - up * up, 0.0)) * vec2(cos(turn), sin(turn)), up) * (p.posH.w * wide * sqrt(-log(1.0 - 0.985 * a.z)));
    float z = dot(at - fr.camPos.xyz, fr.camForward.xyz);

    // Few are bright, most are faint. Where a particle has a part of one to show, some have it and others do not, each fading in at its own time.
    float there = clamp(((glows ? shown.y : shown.x) - float(k) - 0.85 * b.z) / 0.15, 0.0, 1.0);
    float bright = fr.sortMass.w * min(0.45 * pow(max(b.x, 1e-4), -0.55), 9.0) * there * (glows && !data() ? more.y : more.x);
    vec3 color;
    if (fr.mode.x == VIEW_VELOCITY) {
        color = sampleRamp(RAMP_VELOCITY, more.y / fr.gas.z).rgb;
    } else if (data()) {
        color = fr.materialColor[p.attr.z & 15u].rgb;
    } else {
        if (part_ == GALAXY_GAS) {
            color = glows ? light(LIGHT_OF_GAS) : mix(light(LIGHT_OF_NEW), light(LIGHT_OF_HOT), b.y * b.y);
            bright *= glows ? KNOTS.y : KNOTS.x;
        } else {
            // The middle of a galaxy is old. Farther out there are more stars that are still young.
            float out_ = part_ == GALAXY_BULGE ? 0.0 : float(p.attr.y >> 16) / 65535.0 * GALAXY_HOMES;
            float giants = mix(0.34, 0.16, smoothstep(0.3, 1.6, out_)), hot = 0.42 * smoothstep(0.4, 2.6, out_);
            color = light(b.y < giants ? LIGHT_OF_GIANTS : b.y > 1.0 - hot ? LIGHT_OF_HOT : LIGHT_OF_SUNS);
            if (b.y < giants) bright *= 1.35;
        }
        color *= throughDust(at, z);
    }
    if (z < fr.range.x) bright = 0.0;
    bright *= farEnough(at - fr.camPos.xyz);
    float size = fr.starlight.y * (1.0 + 0.16 * log2(max(bright, 1.0)));  // half as wide as that it has 0.6 of its light
    float fades = 0.5 / (size * size);
    vLight = vec4(color * (bright * fades / 3.1415927), fades);
    vSize = pointOf(max(ceil(4.4 * size), 2.0));
    gl_PointSize = vSize;
    gl_Position = bright > 0.0 ? fr.viewProj * vec4(at, 1.0) : vec4(2.0, 2.0, 0.5, 1.0);
}

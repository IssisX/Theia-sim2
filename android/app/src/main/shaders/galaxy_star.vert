#version 460
// One star of a particle of a galaxy, as galaxy_stars.comp has listed it: a point as sharp as the display can show it.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };
layout(std430, set = 0, binding = 4) readonly buffer StarBlock { uint star[]; };
#include "look.glsl"
#include "galaxy_light.glsl"
#include "galaxy_dust.glsl"
layout(location = 0) out flat vec4 vLight;  // of the middle of the point, and how fast it fades from there, per square of a dot
layout(location = 1) out flat float vSize;

const vec3 GIANT = vec3(1.28, 0.62, 0.26), SUNNY = vec3(1.12, 0.93, 0.66), WHITE = vec3(0.80, 0.96, 1.22), BLUE = vec3(0.52, 0.80, 1.75), ROSE = vec3(1.75, 0.34, 0.60);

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
    bool glows = k >= MOST_STARS;  // gas around newborn stars
    if (glows) k -= MOST_STARS;
    vec2 shown = unpackHalf2x16(p.attr.w), more = unpackHalf2x16(p.attr.x);
    uint part_ = partOf(p);
    uvec3 bits = mixed(uvec3(i, k, glows ? 5u : 3u));
    vec3 a = vec3(bits & 0xFFFFu) / 65535.0, b = vec3(bits >> 16) / 65535.0;

    // Spread about the particle so that no gap is left to its neighbors. Newborn stars are still where their cloud is.
    float up = 2.0 * a.x - 1.0, turn = 6.2831853 * a.y, wide = part_ == GALAXY_GAS ? (glows ? 0.28 : 0.42) : part_ == GALAXY_DARK ? 0.0 : 0.95;
    vec3 at = p.posH.xyz + vec3(sqrt(max(1.0 - up * up, 0.0)) * vec2(cos(turn), sin(turn)), up) * (p.posH.w * wide * sqrt(-log(1.0 - 0.985 * a.z)));
    float z = dot(at - fr.camPos.xyz, fr.camForward.xyz);

    // Few are bright, most are faint. The last one of a particle is on its way in or out.
    float bright = fr.sortMass.w * min(0.45 * pow(max(b.x, 1e-4), -0.55), 9.0) * min((glows ? shown.y : shown.x) - float(k), 1.0) * (glows && !data() ? more.y : more.x);
    vec3 color;
    if (fr.mode.x == VIEW_VELOCITY) {
        color = sampleRamp(RAMP_VELOCITY, more.y / fr.gas.z).rgb;
    } else if (data()) {
        color = fr.materialColor[p.attr.z & 15u].rgb;
    } else {
        if (part_ == GALAXY_GAS) {
            color = glows ? ROSE : mix(BLUE, WHITE, b.y * b.y);
        } else {
            // The middle of a galaxy is old. Farther out there are more stars that are still young.
            float out_ = part_ == GALAXY_BULGE ? 0.0 : float(p.attr.y >> 16) / 65535.0 * GALAXY_HOMES;
            float giants = mix(0.34, 0.16, smoothstep(0.3, 1.6, out_)), hot = 0.42 * smoothstep(0.4, 2.6, out_);
            color = b.y < giants ? GIANT : b.y > 1.0 - hot ? WHITE : SUNNY;
            if (b.y < giants) bright *= 1.35;
        }
        color *= throughDust(at, z);
    }
    if (z < fr.range.x) bright = 0.0;
    float size = fr.starlight.y * (1.0 + 0.16 * log2(max(bright, 1.0)));  // half as wide as that it has 0.6 of its light
    float fades = 0.5 / (size * size);
    vLight = vec4(color * (bright * fades / 3.1415927), fades);
    vSize = clamp(ceil(4.4 * size), 2.0, fr.starlight.w);
    gl_PointSize = vSize;
    gl_Position = bright > 0.0 ? fr.viewProj * vec4(at, 1.0) : vec4(2.0, 2.0, 0.5, 1.0);
}

// The picture of a scene with stars: glowing gas, black holes with what is on its last rounds around them, and the sky, whose
// light they bend. Shared by the pass that draws it and the one that takes what is bright enough to shine around itself.
#include "particle.glsl"
#include "lens.glsl"
#include "sky.glsl"
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };
#include "look.glsl"
layout(set = 1, binding = 0) uniform sampler2D gasTex;     // light of the gas and how opaque it is
layout(set = 1, binding = 1) uniform sampler2D depthTex;   // how far away it is, by that
layout(set = 1, binding = 2) uniform sampler2D homeTex;    // where in its star it was at first, by that
layout(set = 1, binding = 3) uniform sampler2D bloomTex;
layout(set = 1, binding = 4) uniform sampler2D frontTex;
layout(set = 1, binding = 5) uniform samplerCube skyTex;   // see space_sky.comp
layout(set = 1, binding = 6) uniform sampler3D grainTex;   // see space_grain.comp
#include "star.glsl"
#include "disc.glsl"

struct Gas {
    vec3 light;   // by how opaque it is
    float share;  // how opaque it is
    float z;
};
Gas gasAt(vec2 uv, vec3 ray) {
    vec4 g = textureLod(gasTex, uv, 0.0);
    float share = max(g.a, 1e-4);
    vec3 home = textureLod(homeTex, uv, 0.0).xyz / share;
    float size = max(length(dFdx(home)), length(dFdy(home)));
    Gas gas = Gas(g.rgb, g.a, g.a > 1e-3 ? textureLod(depthTex, uv, 0.0).r / g.a : 1e6);
    if (g.a < 0.02 || fr.mode.x != VIEW_THERMAL) return gas;
    // Where there is enough of it gas looks as if it had a surface.
    float thick = -log(max(1.0 - g.a, 5e-4)), solid = smoothstep(0.8, 1.9, thick), calm = calmAt(ray);
    // Around a star that is whole the few particles far out are no more than a haze.
    float thin = g.a * mix(1.0, 0.35 * g.a, calm);
    vec3 color = g.rgb / g.a * mix(vec3(1.0), vec3(0.8, 0.45, 0.25), calm * (1.0 - solid));
    color *= mix(tinted(strandsAt(home, size, calm, thin)), tinted(surfaceAt(home, size)), solid);
    gas.share = mix(thin, 1.0, solid);
    gas.light = color * gas.share;
    return gas;
}

// `way`: into which the light at a dot of the picture came from, `blur`: how much of the sky that dot takes in, as an angle,
// `dots`: how much it would without black holes.
vec3 skyAt(vec3 way, float blur, float dots) {
    blur = clamp(blur, dots, 40.0 * dots);
    vec3 band = textureLod(skyTex, way, log2(blur * 0.5 * float(SPACE_SKY))).rgb;
    float crowd = min(dot(band, vec3(2.2)), 1.0);
    return band * 0.75 + starsAt(way, 15.0, 0.34, 7.0, blur, dots) + 0.45 * starsAt(way, 53.0, 0.30, 6.0, blur, dots) +
           (0.16 + 0.20 * crowd) * starsAt(way, 171.0, 0.16 + 0.60 * crowd, 4.0, blur, dots) +
           0.30 * crowd * starsAt(way, 611.0, 0.75 * crowd, 3.0, blur, dots);
}

// The light that comes in at a dot of the picture, but for that of shocks and the shine of bright things.
vec3 lightAt(vec2 uv, bool sky) {
    vec3 ray = viewRay(uv * 2.0 - 1.0), way = ray;
    Gas gas = gasAt(uv, ray);
    vec3 color = vec3(0.0);
    float left = 1.0, dots = 2.0 / (fr.camPos.w * fr.output_.y);
    bool over = false;  // whether the gas is in already
    // From the nearest hole to the farthest, if there are several.
    bool done[MAX_HOLES] = bool[MAX_HOLES](false, false, false, false);
    for (uint n = 0u; n < MAX_HOLES; ++n) {
        uint k = MAX_HOLES;
        float nearest = 1e9;
        for (uint j = 0u; j < MAX_HOLES; ++j) {
            float z = dot(fr.hole[j].xyz - fr.camPos.xyz, fr.camForward.xyz);
            if (!done[j] && fr.hole[j].w > 0.0 && z > 0.0 && z < nearest) {
                nearest = z;
                k = j;
            }
        }
        if (k == MAX_HOLES) break;
        done[k] = true;
        vec3 to = fr.hole[k].xyz - fr.camPos.xyz, miss = to - ray * dot(to, ray);
        float b = length(miss), away = b / fr.hole[k].w;
        if (!over && gas.z < nearest) {
            color += left * gas.light;
            left *= 1.0 - gas.share;
            over = true;
        }
        float wide = max(fwidth(away), 1e-5);  // two dots far off can be equally far away
        if (fr.holeDisc[k].w > 0.0 && fr.mode.x == VIEW_THERMAL) {
            addDisc(k, ray, sky ? dots : 4.0 * dots, color, left);
            color += left * threadAt(k, away, wide, -miss / max(b, 1e-9), ray);
        }
        left *= smoothstep(SHADOW - wide, SHADOW + wide, away);
        float turn = bending(max(away, SHADOW * 1.0002));
        way = normalize(way * cos(turn) + miss / max(b, 1e-9) * sin(turn));
    }
    if (!over) {
        color += left * gas.light;
        left *= 1.0 - gas.share;
    }
    if (fr.mode.x == VIEW_THERMAL && left > 0.004) color += left * airAt(ray, sky ? dots : 4.0 * dots);
    float blur = max(max(length(dFdx(way)), length(dFdy(way))), 1e-7);
    if (sky && fr.space.x > 0.0 && left > 0.004) color += skyAt(way, blur, dots) * (left * fr.space.x);
    return color;
}

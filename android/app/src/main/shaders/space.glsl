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

// How gas looks that came from `home`, by how opaque it is. `size`: how far apart two dots of the picture are there, and how
// even that is. `calm`:
// how far a star that is whole reaches over the dot, `disc`: how much of the dot its disc takes up, and `facing`: how
// squarely that is looked at. `belongs`: which matter of that star should be there.
vec4 gasAt(vec4 g, vec3 home, vec2 size, float calm, float disc, float facing, vec3 belongs) {
    if (g.a < 0.002 || fr.mode.x != VIEW_THERMAL) return g;
    // Where another star has struck, or has come between, it looks like stirred gas, while the rest of the star is still whole.
    calm *= 1.0 - smoothstep(0.28, 0.50, length(home - belongs));
    // Where there is enough of it gas looks as if it had a surface. That of a star ends in a sharp rim, and the few particles
    // farther out are no more than a haze.
    float thick = -log(max(1.0 - g.a, 5e-4)), solid = max(smoothstep(0.8, 1.9, thick), calm * disc * smoothstep(0.02, 0.15, g.a));
    float thin = g.a * mix(1.0, 0.35 * g.a, calm);
    vec3 color = g.rgb / g.a;
    float hot = smoothstep(0.35, 0.95, color.b / max(color.r, 1e-3));
    color *= mix(vec3(1.0), vec3(0.8, 0.45, 0.25), calm * (1.0 - solid));
    vec3 rim = vec3(0.50, 0.30, 0.16);
    color *= mix(vec3(1.0), rim + (1.0 - rim) * sqrt(facing), calm * disc);
    // At the edge of stirred gas one looks into less of it, and so into cooler gas that lies higher: flames.
    vec3 flames = mix(vec3(0.85, 0.20, 0.15), vec3(1.0, 0.46, 0.17), smoothstep(0.02, 0.45, thick));
    color *= mix(mix(flames, vec3(1.0), smoothstep(0.1, 2.6, thick)), vec3(1.0), calm);
    vec4 swirls = swirlsAt(home, size.x, size.y, mix(2.2, 5.0, solid));
    color *= mix(tinted(strandsAt(swirls, calm, thin), hot), tinted(surfaceAt(home, size.x, swirls, calm), hot), solid);
    float share = mix(thin, 1.0, solid);
    return vec4(color * share, share);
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
    float dots = (sky ? 2.0 : 8.0) / (fr.camPos.w * fr.output_.y);  // the shine is worked out for a quarter of the size
    vec4 g = textureLod(gasTex, uv, 0.0);
    float z = g.a > 1e-3 ? textureLod(depthTex, uv, 0.0).r / g.a : 1e6;
    vec3 home = textureLod(homeTex, uv, 0.0).xyz / max(g.a, 1e-4);
    vec3 right = dFdx(home), down = dFdy(home);
    float a = dot(right, right), b = dot(down, down), c = dot(right, down), sum = 0.5 * (a + b), apart = sqrt(0.25 * (a - b) * (a - b) + c * c);
    vec2 size = vec2(sqrt(sum + apart), sqrt(max(sum - apart, 0.0) / max(sum + apart, 1e-20)));
    bool glows = fr.mode.x == VIEW_THERMAL;
    // From the eye to the nearest hole, on to the next one and out into the sky. `from`: where light that goes straight
    // `way` would have come by.
    vec3 eye = fr.camPos.xyz, look = viewRay(uv * 2.0 - 1.0), from = eye, way = look, color = vec3(0.0);
    float left = 1.0, passed = -1e9;
    for (uint k = 0u; k <= MAX_HOLES; ++k) {
        float horizon = k < MAX_HOLES ? fr.hole[k].w : 0.0, next = horizon > 0.0 ? dot(fr.hole[k].xyz - eye, fr.camForward.xyz) : 1e9;
        // What is in front of that hole.
        float calm = 0.0, disc = 0.0, facing = 0.0;
        vec3 around = vec3(0.0), over = vec3(0.0), belongs = vec3(0.0);
        for (uint j = 0u; glows && j < uint(fr.space.z); ++j) {
            float far = starDepth(j);
            if (far <= passed || far > next) continue;
            Air air = airAt(j, look, dots);
            float seen = z < far - 1.3 * fr.star[j].w ? 1.0 - g.a : 1.0;
            around += seen * air.around;
            over += seen * air.over;
            if (air.calm > 0.0 && air.disc >= disc) {
                calm = air.calm;
                disc = air.disc;
                facing = air.facing;
                belongs = air.home;
            }
        }
        color += left * over;
        if (z > passed && z <= next) {
            vec4 gas = gasAt(g, home, size, calm, disc, facing, belongs);
            color += left * gas.rgb;
            left *= 1.0 - gas.a;
        }
        color += left * around;
        if (horizon <= 0.0) break;

        vec3 to = fr.hole[k].xyz - from;
        float along = dot(to, way);
        vec3 miss = to - way * along;
        float near = length(miss), away = near / horizon, wide = max(fwidth(away), 1e-4);
        miss /= max(near, 1e-9);
        if (along > 0.0) {
            if (glows) {
                if (fr.holeDisc[k].w > 0.0) addDisc(k, from, way, dots, color, left);
                color += left * threadAt(k, away, wide, -miss, way);
            }
            left *= smoothstep(SHADOW - wide, SHADOW + wide, away);
        }
        // Half of the turn comes before the light is nearest to the hole and half after that. The eye is not infinitely far away.
        float turn = 0.5 * bending(max(away, SHADOW * 1.0002)) * (1.0 + along / max(length(to), 1e-9));
        vec3 nearest = from + way * along;
        way = normalize(way * cos(turn) + miss * sin(turn));
        from = nearest - way * along;
        passed = next;
    }
    float blur = max(length(dFdx(way)), length(dFdy(way)));
    if (sky && fr.space.x > 0.0 && left > 0.004) color += skyAt(way, blur, dots) * (left * fr.space.x);
    return color;
}

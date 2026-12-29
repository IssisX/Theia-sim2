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
#include "globe.glsl"

// How gas looks that came from `home`, by how opaque it is. `size`: how far apart two dots of the picture are there, how even
// that is, and how far apart its top and bottom would be. `star`: what a star that is whole is like there.
vec4 gasAt(vec4 g, vec3 home, vec3 size, Air star) {
    if (g.a < 0.002 || fr.mode.x != VIEW_THERMAL) return g;
    float calm = star.calm;
    // Where there is enough of it gas looks as if it had a surface. That of a star ends in a sharp rim, and the few particles
    // farther out are no more than a haze.
    float thick = -log(max(1.0 - g.a, 5e-4)), solid = max(smoothstep(0.8, 1.9, thick), calm * star.disc * smoothstep(0.02, 0.15, g.a));
    float thin = g.a * mix(1.0, 0.35 * g.a, calm);
    vec3 color = g.rgb / g.a;
    float hot = smoothstep(0.35, 0.95, color.b / max(color.r, 1e-3));
    color *= mix(vec3(1.0), vec3(0.8, 0.45, 0.25), calm * (1.0 - solid));
    // At the edge of stirred gas one looks into less of it, and so into cooler gas that lies higher: flames.
    vec3 flames = mix(vec3(0.85, 0.20, 0.15), vec3(1.0, 0.46, 0.17), smoothstep(0.02, 0.45, thick));
    color *= mix(mix(flames, vec3(1.0), smoothstep(0.1, 2.6, thick)), vec3(1.0), calm);
    vec4 swirls = swirlsAt(home, size, mix(2.2, 5.0, solid));
    color *= mix(tinted(strandsAt(swirls, calm, thin), hot), tinted(surfaceAt(star.deep > 0.5 ? star.home : home, size.x, swirls, calm, star.deep), hot), solid);
    float share = mix(thin, 1.0, solid);
    return vec4(color * share, share);
}

// `way`: into which the light at a dot of the picture came from, `blur`: how much of the sky that dot takes in, as an angle,
// `dots`: how much it would without black holes.
vec3 skyAt(vec3 way, float blur, float dots) {
    blur = clamp(blur, dots, 40.0 * dots);
    vec3 band = textureLod(skyTex, way, log2(blur * 0.5 * float(SPACE_SKY))).rgb;
    float crowd = min(dot(band, vec3(2.2)), 1.0), fine = 2.0 / (fr.camPos.w * fr.output_.y);
    return band * 0.75 + starsAt(way, 15.0, 0.34, 7.0, blur, fine) + 0.45 * starsAt(way, 53.0, 0.30, 6.0, blur, fine) +
           (0.16 + 0.20 * crowd) * starsAt(way, 171.0, 0.16 + 0.60 * crowd, 4.0, blur, fine) +
           0.30 * crowd * starsAt(way, 611.0, 0.75 * crowd, 3.0, blur, fine);
}

// Puts something behind all there is.
void under(inout vec4 all_, vec4 one) { all_ += (1.0 - all_.a) * one; }

// Where in its star the gas beside a dot was at first, or `here` if there is none.
vec3 homeBeside(vec2 uv, vec3 here) {
    vec4 h = textureLod(homeTex, uv, 0.0);
    return h.a > 0.002 ? h.xyz / h.a : here;
}

// The light that comes in at a dot of the picture, but for that of shocks and the shine of bright things.
vec3 lightAt(vec2 uv, bool sky) {
    float row = abs(dFdy(uv.y)), dots = 2.0 * row / fr.camPos.w;  // the size of a dot, which is not always one of the display
    vec2 beside = vec2(dFdx(uv.x), dFdy(uv.y));                    // to the next dot
    vec4 g = textureLod(gasTex, uv, 0.0);
    float z = g.a > 1e-3 ? textureLod(depthTex, uv, 0.0).r / g.a : 1e6;
    vec3 home = textureLod(homeTex, uv, 0.0).xyz / max(g.a, 1e-4);
    bool glows = fr.mode.x == VIEW_THERMAL;
    // From the eye to the nearest hole, on to the next one and out into the sky. `from`: where light that goes straight
    // `way` would have come by.
    vec3 eye = fr.camPos.xyz, look = viewRay(uv * 2.0 - 1.0), from = eye, way = look, color = vec3(0.0);
    float left = 1.0, passed = -1e9, hides[MAX_POINTS], turnedBy = 0.0;  // how much each planet hides there, and how far one hole has turned the light
    uint planet = 0u;
    for (uint k = 0u; k <= MAX_HOLES; ++k) {
        float horizon = k < MAX_HOLES ? fr.hole[k].w : 0.0, next = horizon > 0.0 ? dot(fr.hole[k].xyz - eye, fr.camForward.xyz) : 1e9;
        // What is in front of that hole. Planets, the nearest first, before the gas there and behind it:
        vec4 layers = vec4(0.0), last = vec4(0.0);
        uint first = planet;
        for (; planet < uint(fr.gas.w); ++planet) {
            vec3 toward, miss = pastGlobe(planet, look, toward);
            float far = globeDepth(planet), size = max(max(length(dFdx(miss)), length(dFdy(miss))), 1e-5);
            if (far > next) break;
            hides[planet] = 0.0;
            if (far <= 0.0 || length(miss) > 1.25 + max(fr.globeLook[planet].w - 1.0, 0.0) * 2.0 + size) continue;
            vec4 one = globeAt(planet, miss, toward, size);
            hides[planet] = one.a;
            if (far < z) under(layers, one); else under(last, one);
        }
        // Stars and their gas.
        Air star = Air(0.0, 0.0, 0.0, vec3(0.0), 0.0, 0.0, vec3(0.0), vec3(0.0));
        vec3 around = vec3(0.0), over = vec3(0.0), sums = vec3(0.0);
        float most = 0.0, all_ = 0.0;
        for (uint j = 0u; glows && j < uint(fr.space.z); ++j) {
            float far = starDepth(j);
            if (far <= passed || far > next) continue;
            Air air = airAt(j, look, dots);
            float seen = z < 0.995 * far - 1.3 * fr.star[j].w ? 1.0 - g.a : 1.0;  // how far away gas is is known to a few in a thousand
            for (uint i = first; i < planet && globeDepth(i) < far; ++i) seen *= 1.0 - hides[i];
            around += seen * air.around;
            over += seen * air.over;
            if (air.calm <= 0.0) continue;
            // Where another star has struck, or has come between, there is other gas than there should be, and it looks stirred,
            // while the rest of the star is still whole. So where two of them cover each other, the gas tells whose it is.
            float other = length(home - air.home);
            air.calm *= 1.0 - smoothstep(0.28, 0.50, other * (1.0 - 0.5 * air.deep));
            float fits = air.calm / (0.05 + other + abs(z - air.front) / fr.star[j].w);
            if (fits > most || (fits == most && air.disc >= star.disc)) star = air;
            most = max(most, fits);
            fits *= fits;
            sums += fits * vec3(air.calm, air.disc, air.facing);
            all_ += fits;
        }
        if (all_ > 0.0) {
            star.calm = sums.x / all_;
            star.disc = sums.y / all_;
            star.facing = sums.z / all_;
        }
        color += left * over;
        // Where gas came from is known only as finely as there are particles. As long as that agrees with a star that is whole,
        // it is where that says. How deep one looks into the star does not matter.
        float aside = length(home - star.home * clamp(dot(home, star.home) / max(dot(star.home, star.home), 1e-6), 0.7, 1.1));
        float whole = smoothstep(0.0, 0.3, star.calm) * (1.0 - smoothstep(0.10, 0.28, aside));
        vec3 was = mix(home, star.home, whole), right = dFdx(was), down = dFdy(was);
        if (glows && g.a > 0.002 && whole < 1.0) {
            // How fast that changes decides how large the swirls of stirred gas are. Told from one dot to the next it would be
            // another one in each block of 2 x 2 dots. Close by, where a particle is many dots wide, it changes by less within a few
            // dots than this picture can hold. So it is told from about as far away as half a particle.
            float far = max(min(0.5 * sqrt(fr.gas.y * fr.replay.z) / (z * dots), 0.05 / row), 4.0);
            vec2 there = far * beside;
            right = mix((homeBeside(uv + vec2(there.x, 0.0), home) - homeBeside(uv - vec2(there.x, 0.0), home)) / (2.0 * far), right, whole);
            down = mix((homeBeside(uv + vec2(0.0, there.y), home) - homeBeside(uv - vec2(0.0, there.y), home)) / (2.0 * far), down, whole);
        }
        float a = dot(right, right), b = dot(down, down), c = dot(right, down), sum = 0.5 * (a + b), apart = sqrt(0.25 * (a - b) * (a - b) + c * c);
        vec3 size = vec3(max(sqrt(sum + apart), 1e-6), sqrt(max(sum - apart, 0.0) / max(sum + apart, 1e-12)), 0.0);
        size.z = size.x / row;
        vec4 gas = z > passed && z <= next ? gasAt(g, was, size, star) : vec4(0.0);
        under(layers, gas);
        under(layers, last);
        color += left * (layers.rgb + (1.0 - gas.a) * around);
        left *= 1.0 - layers.a;
        if (horizon <= 0.0) break;

        vec3 to = fr.hole[k].xyz - from, aim = way;
        if (fr.hole[1].w > 0.0) {
            // Light does not turn at one point of its way past a hole, but along a hyperbola. So beside this hole it has taken only a
            // part of its turn by another one, be that behind this one or in front. What another one has turned far comes from there.
            vec3 straight = fr.hole[k].xyz - eye, off = vec3(0.0), then = look;
            float reach = dot(straight, look), wideOf = length(straight - look * reach);
            for (uint i = 0u; i < MAX_HOLES && fr.hole[i].w > 0.0; ++i) {
                if (i == k) continue;
                vec3 other = fr.hole[i].xyz - eye;
                float past = dot(other, look), gone = max(length(vec2(reach - past, wideOf)), horizon);
                other -= look * past + (straight - look * reach) * horizon * (1.0 / (gone + abs(reach - past)) - 0.5 / gone);  // this hole has pulled at it too
                vec2 pull = pulled(max(length(other), 1e-2 * fr.hole[i].w), past, fr.hole[i].w, reach);
                off += other * pull.x;
                then += other * pull.y;
            }
            then = normalize(then);
            float sharp = smoothstep(0.7, 1.2, turnedBy);
            to = mix(straight + (then - look) * reach - off, to, sharp);
            aim = normalize(mix(then, way, sharp));
        }
        float along = dot(to, aim), far = max(length(to), 1e-9), here = far / horizon, ahead = along / far;
        vec3 miss = to - aim * along;
        float near = length(miss), rim = outside(here, ahead, near / far), wide = max(fwidth(rim), 1e-4);
        vec3 across = dFdx(miss), below = dFdy(miss);
        miss /= max(near, 1e-9);
        vec2 spread = vec2(dots);  // the angle between two dots, toward the hole and sideways. One before it has changed that
        if (fr.hole[1].w > 0.0 && ahead > 0.5) {
            float toward = length(vec2(dot(across, miss), dot(below, miss)));
            spread = vec2(toward, sqrt(max(dot(across, across) + dot(below, below) - toward * toward, 0.0))) / max(along, 1e-6);
        }
        if (glows) {  // the eye can be in the middle of it, with some of it behind
            if (fr.holeDisc[k].w > 0.0) addDisc(k, fr.hole[k].xyz - to, aim, spread, dots, color, left);
            color += left * threadAt(k, rim, ahead, wide, -miss, aim);
        }
        left *= smoothstep(-wide, wide, rim);
        float turn = turned(here, ahead, near / far), less = cos(turn) - 1.0, side = sin(turn), on = dot(way, aim), by = dot(way, miss);
        float reach = dot(fr.hole[k].xyz - from, way);
        vec3 nearest = from + way * reach;
        way = normalize(way + aim * (on * less - by * side) + miss * (by * less + on * side));
        // Light that has turned far goes on from there. Had it come straight, what lies on that side of the hole would be seen beside it too.
        from = nearest - way * (reach > 0.0 ? reach * (1.0 - smoothstep(0.8, 1.4, turn)) : reach);
        turnedBy = max(turnedBy, turn);
        passed = next;
    }
    float blur = max(max(length(dFdx(way)), length(dFdy(way))), 1e-7);
    if (sky && fr.space.x > 0.0 && left > 0.004) color += skyAt(way, blur, dots) * (left * fr.space.x);
    return color;
}

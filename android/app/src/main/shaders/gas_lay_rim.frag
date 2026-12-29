#version 460
// The same as gas_lay.frag near the rims of stars that are drawn in larger dots. There each of the nine larger dots around this one
// counts by how much of this one is on the same side of each rim.
#include "gas_lay.glsl"
#include "fit.glsl"
#include "disc_on_picture.glsl"

// How much of the longest way through a star is left at a place on the picture, squared, and how that changes to the right and down.
vec3 leftAt(uint o, vec2 at) {
    vec3 eye = fit[o + 7u].xyz, right = fit[o + 9u].xyz, down = fit[o + 10u].xyz, ahead = fit[o + 8u].xyz + right * at.x + down * at.y;
    float to = dot(eye, ahead) / dot(ahead, ahead), rim = fit[o + 11u].x;
    vec3 off = eye - ahead * to;
    return vec3(rim * rim - dot(off, off), 2.0 * to * vec2(dot(off, right), dot(off, down))) / (rim * rim);
}
// How bright a star is, compared with the middle of its disc, where that much of the longest way through it is left, squared. `falls`:
// how far that goes for it. See gas.vert.
vec3 dimmed(float left, vec3 light, float falls) {
    float hot = clamp(1.7 * light.b / light.r - 0.6, 0.0, 1.0);
    vec3 more = mix(vec3(0.84, 0.95, 0.99), vec3(0.85), hot) * falls;
    return 1.0 - more + more * pow(vec3(clamp(left, 1e-4, 1.0)), vec3(0.5, mix(vec2(0.75, 1.25), vec2(0.5), hot)));
}

void main() {
    vec2 at = gl_FragCoord.xy / float(WIDE_DOTS) + 1.0, f = fract(at) - 0.5, here = fromMiddle(gl_FragCoord.xy * fr.soft.zw);
    ivec2 first = ivec2(at) - 1, part = ivec2(textureSize(where_, 0).x, 0);
    float own = ownDepth();
    if (texelFetch(where_, first + 1, 0).z < RIM_NEAR) discard;
    vec3 x = vec3(0.5 * (0.5 - f.x) * (0.5 - f.x), 0.375 - 0.5 * f.x * f.x, 0.5 * (0.5 + f.x) * (0.5 + f.x));
    vec3 y = vec3(0.5 * (0.5 - f.y) * (0.5 - f.y), 0.375 - 0.5 * f.y * f.y, 0.5 * (0.5 + f.y) * (0.5 + f.y));
    mat3 share = outerProduct(x, y), counts = share, seen = mat3(0.0), discs;
    // Half a number more: a GPU may divide a little too low, and mod() would be off by all of what it divides by.
    for (int n = 0; n < 9; ++n) discs[n / 3][n % 3] = texelFetch(where_, first + ivec2(n % 3, n / 3), 0).z + 0.5;

    uint its = 0u;  // the star that is seen here
    float front = 1e9;
    for (uint k = 0u; k < uint(fr.space.z); ++k) {
        uint o = k * STAR_VECS;
        float one = fit[o + 11u].z;
        if (one <= 0.0) continue;
        // The gas at a rim ends as gently as that of a star that is drawn in the usual dots.
        float covered = 1.0 - exp(-exp2(clamp(1.2 * insideDisc(o, here).y - 4.5, -20.0, 5.0)));
        mat3 in_ = mat3(step(one, mod(discs[0], 2.0 * one)), step(one, mod(discs[1], 2.0 * one)), step(one, mod(discs[2], 2.0 * one)));
        float within = dot(share[0], in_[0]) + dot(share[1], in_[1]) + dot(share[2], in_[2]);
        float beside = (1.0 - covered) / max(1.0 - within, 1e-3), inside = covered / max(within, 1e-3);
        counts = matrixCompMult(counts, in_ * (inside - beside) + beside);
        if (covered > 0.5 && starDepth(k) < front) {
            front = starDepth(k);
            its = k;
            seen = in_;
        }
    }
    vec4 color = vec4(0.0), star = vec4(0.0);
    vec3 home = vec3(0.0), aside = vec3(0.0);
    vec2 far = vec2(0.0);
    float all_ = 0.0;
    for (int n = 0; n < 9; ++n) {
        ivec2 at_ = ivec2(n % 3, n / 3), from = first + at_ + int(pc.before) * part;
        float w = counts[at_.y][at_.x] + 1e-3 * share[at_.y][at_.x], on = w * seen[at_.y][at_.x];  // where none is on the same side they all count
        vec4 c = texelFetch(wideColor, from, 0), h = texelFetch(wideHome, from, 0);
        vec2 d = texelFetch(wideDepth, from, 0).rg;
        if (pc.before != 0u) {
            float t = between(texelFetch(where_, first + at_, 0), own);
            c = mix(c, texelFetch(wideColor, from + part, 0), t);
            h = mix(h, texelFetch(wideHome, from + part, 0), t);
            d = mix(d, texelFetch(wideDepth, from + part, 0).rg, t);
        }
        color += w * c;
        star += on * c;
        far += w * d;
        home += w * h.rgb;
        all_ += w;
        aside += on * vec3(vec2(at_) - 1.0 - f, 1.0);
    }
    // The light of that star falls off so steeply at its rim that the larger dots, which lie farther in, are too bright for this one.
    if (star.a > 1e-3) {
        vec3 left = leftAt(its * STAR_VECS, here), light = fr.starColor[its].rgb;
        float falls = far.y / color.a, there = left.x + dot(left.yz, aside.xy / aside.z * 2.0 * float(WIDE_DOTS) * fr.soft.zw);
        color.rgb += star.rgb * (dimmed(left.x, light, falls) / dimmed(there, light, falls) - 1.0);
    }
    lay(color / all_, far.x / all_, home / all_);
}

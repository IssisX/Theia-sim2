#version 460
// For gas_wide.frag and gas_lay.frag, in dots WIDE_DOTS times as large as those of the gas:
// - How far away the nearest gas around is that needs every dot, and how far behind that the farthest: a near thread of gas can lie right
//   beside one far behind it. Where they are not much farther apart than the smallest of the wide gas is thick the second is 0 and the
//   first one is in the middle.
// - Which stars that are drawn in larger dots have their disc over the middle of this one, a bit each, and RIM_NEAR if a dot beside it
//   has others.
// - 1 where there is such gas, else 0, as the first two.
#include "particle.glsl"
#include "fit.glsl"
#include "disc_on_picture.glsl"
layout(set = 1, binding = 11) uniform sampler2D ownTex;  // see gas_keep.frag
layout(location = 0) out vec4 outWhere;

void main() {
    vec2 middle = (gl_FragCoord.xy - 1.0) * float(WIDE_DOTS), size = vec2(textureSize(ownTex, 0)), all_ = vec2(0.0);
    vec4 near = vec4(1e9), far = vec4(0.0);
    // All dots that look at this one.
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 6; ++x) {
            vec2 corner = (middle + 2.0 * vec2(x, y) - 5.0) / size;  // where four dots meet
            vec4 depth = textureGather(ownTex, corner, 0), much = textureGather(ownTex, corner, 1), at = depth / max(much, 1e-3);
            bvec4 there = greaterThan(much, vec4(0.02));  // next to nothing tells nothing
            near = mix(near, min(near, at), there);
            far = mix(far, max(far, at), there);
            all_ += vec2(dot(depth, vec4(1.0)), dot(much, vec4(1.0)));
        }
    vec2 depths = vec2(min(min(near.x, near.y), min(near.z, near.w)), max(max(far.x, far.y), max(far.z, far.w)));
    if (depths.y == 0.0) depths = vec2(all_.x / max(all_.y, 1e-3));
    float half_ = 0.5 * (depths.y - depths.x), apart = half_ * smoothstep(4.0, 8.0, half_ / largeDotAt(depths.x));
    depths = all_.y > 1e-3 ? vec2(depths.x + half_ - apart, 2.0 * apart) : vec2(0.0);

    float discs = 0.0;
    bool rim = false;
    for (uint k = 0u; k < uint(fr.space.z); ++k) {
        float one = fit[k * STAR_VECS + 11u].z;
        if (one <= 0.0) continue;
        bool here = insideDisc(k * STAR_VECS, fromMiddle(middle / size)).y > 0.0;
        if (here) discs += one;
        for (int n = 0; n < 9; ++n) {
            vec2 beside = middle + float(WIDE_DOTS) * (vec2(n % 3, n / 3) - 1.0);
            if ((insideDisc(k * STAR_VECS, fromMiddle(beside / size)).y > 0.0) != here) rim = true;
        }
    }
    outWhere = vec4(depths, discs + (rim ? RIM_NEAR : 0.0), all_.y > 1e-3 ? 1.0 : 0.0);
}

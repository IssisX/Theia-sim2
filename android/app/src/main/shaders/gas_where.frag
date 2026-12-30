#version 460
// For gas_wide.frag and gas_lay.frag, in dots WIDE_DOTS times as large as those of the gas:
// - How far away the nearest gas around is that needs every dot, and how far behind that the farthest: a near thread of gas can lie right
//   beside one far behind it. Where there is no such gap the second is 0 and the first is how far away it is on average.
// - Which stars that are drawn in larger dots have their disc over the middle of this one, a bit each, and RIM_NEAR if a dot beside it
//   has others.
// - 1 where there is such gas, else 0, as the first two.
#include "particle.glsl"
#include "fit.glsl"
#include "disc_on_picture.glsl"
layout(set = 1, binding = 11) uniform sampler2D ownTex;  // see gas_keep.frag
layout(location = 0) out vec4 outWhere;

void main() {
    vec2 middle = (gl_FragCoord.xy - 1.0) * float(WIDE_DOTS), size = vec2(textureSize(ownTex, 0)), ends = vec2(0.0);
    vec4 near = vec4(1e9), far = vec4(-1e9), mean = vec4(0.0);  // how far to the right, down and behind they are, and how much there is
    vec3 aside = vec3(0.0), behind = vec3(0.0);  // these times each other: right and down, then behind and all three
    float one = 0.0;
    // All dots that look at this one, those close by count more. How far they are behind one of them, so that enough digits are left.
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 6; ++x) {
            vec2 k = vec2(x, y) - 2.5, w = 3.0 - abs(k), corner = (middle + 2.0 * k) / size;  // where four dots meet
            vec4 much = textureGather(ownTex, corner, 1), is = step(1e-4, much), at = is * textureGather(ownTex, corner, 0) / max(much, 1e-4);
            if (one == 0.0) one = max(max(at.x, at.y), max(at.z, at.w));
            at -= one;
            bvec4 there = greaterThan(much, vec4(0.02));  // next to nothing tells no end
            near = mix(near, min(near, at), there);
            far = mix(far, max(far, at), there);
            much *= is * w.x * w.y;
            vec4 right = 2.0 * k.x + vec4(-0.5, 0.5, 0.5, -0.5), down = 2.0 * k.y + vec4(0.5, 0.5, -0.5, -0.5);
            mean += vec4(dot(much, right), dot(much, down), dot(much, at), dot(much, vec4(1.0)));
            aside += vec3(dot(much, right * right), dot(much, right * down), dot(much, down * down));
            behind += vec3(dot(much, right * at), dot(much, down * at), dot(much, at * at));
        }
    if (mean.w > 0.0) {
        mean.xyz /= mean.w;
        aside = aside / mean.w - mean.xxy * mean.xyy + vec3(0.1, 0.0, 0.1);
        behind = behind / mean.w - mean.xyz * mean.z;
        // How far they are off a plane through them. A star's surface that is seen at a slant is no gap.
        float off = behind.z - (aside.z * behind.x * behind.x - 2.0 * aside.y * behind.x * behind.y + aside.x * behind.y * behind.y) / (aside.x * aside.z - aside.y * aside.y);
        ends = vec2(min(min(near.x, near.y), min(near.z, near.w)), max(max(far.x, far.y), max(far.z, far.w)));
        ends = ends.y < ends.x ? mean.zz : mix(mean.zz, ends, smoothstep(0.1, 0.5, sqrt(max(off, 0.0)) / largeDotAt(one + ends.x)));
    }

    float discs = 0.0;
    bool rim = false;
    for (uint k = 0u; k < uint(fr.space.z); ++k) {
        float bit = fit[k * STAR_VECS + 11u].z;
        if (bit <= 0.0) continue;
        bool here = insideDisc(k * STAR_VECS, fromMiddle(middle / size)).y > 0.0;
        if (here) discs += bit;
        for (int n = 0; n < 9; ++n) {
            vec2 beside = middle + float(WIDE_DOTS) * (vec2(n % 3, n / 3) - 1.0);
            if ((insideDisc(k * STAR_VECS, fromMiddle(beside / size)).y > 0.0) != here) rim = true;
        }
    }
    outWhere = vec4(one + ends.x, ends.y - ends.x, discs + (rim ? RIM_NEAR : 0.0), mean.w > 0.0 ? 1.0 : 0.0);
}

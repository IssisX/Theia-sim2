#version 460
// For gas_wide.frag and gas_lay.frag, in dots WIDE_DOTS times as large as those of the gas:
// - How far away the gas around is that needs every dot, to know what is before that and what is behind it. A near thread of gas can lie
//   right beside one far behind it, so these are two depths: just those two, or else the two that have the mean, the spread and the lean
//   of all dots that look at this one, the nearer ones more.
// - Which stars that are drawn in larger dots have their disc over the middle of this one, a bit each, and RIM_NEAR if a dot beside it
//   has others.
// - 1 where there is such gas, else 0, as the two depths.
#include "particle.glsl"
#include "fit.glsl"
#include "disc_on_picture.glsl"
layout(set = 1, binding = 11) uniform sampler2D ownTex;  // see gas_keep.frag
layout(location = 0) out vec4 outWhere;

void main() {
    vec2 middle = (gl_FragCoord.xy - 1.0) * float(WIDE_DOTS), size = vec2(textureSize(ownTex, 0));
    vec3 sum = vec3(0.0);  // of how far they are behind one of them, that squared and cubed
    float all_ = 0.0, one = 0.0;
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 6; ++x) {
            vec2 k = vec2(x, y) - 2.5, w = 3.0 - abs(k), corner = (middle + 2.0 * k) / size;  // where four dots meet
            vec4 much = textureGather(ownTex, corner, 1), is = step(1e-3, much), far = is * textureGather(ownTex, corner, 0) / max(much, 1e-3);
            if (one == 0.0) one = max(max(far.x, far.y), max(far.z, far.w));
            vec4 d = far - one;
            much *= is * w.x * w.y;
            all_ += dot(much, vec4(1.0));
            sum += vec3(dot(much, d), dot(much, d * d), dot(much, d * d * d));
        }
    vec3 depths = vec3(0.0);
    if (all_ > 1e-3) {
        sum /= all_;
        float spread = max(sqrt(max(sum.y - sum.x * sum.x, 0.0)), 1e-3 * (one + sum.x));
        float lean = 0.5 * (sum.z - 3.0 * sum.x * sum.y + 2.0 * sum.x * sum.x * sum.x) / (spread * spread * spread);
        depths = vec3(one + sum.x + spread * (lean + vec2(-1.0, 1.0) * sqrt(1.0 + lean * lean)), 1.0);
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
    outWhere = vec4(depths.xy, discs + (rim ? RIM_NEAR : 0.0), depths.z);
}

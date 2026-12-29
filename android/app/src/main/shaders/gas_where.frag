#version 460
// For gas_wide.frag and gas_lay.frag, in dots WIDE_DOTS times as large as those of the gas:
// - How far away the gas is that needs every dot, to know what is behind that and what is before it. 0 where there is none. The mean
//   of all dots around that look at this one, the nearer ones more.
// - Which stars that are drawn in larger dots have their disc over the middle of this one, a bit each, and RIM_NEAR if a dot beside it
//   has others.
#include "particle.glsl"
#include "fit.glsl"
#include "disc_on_picture.glsl"
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(location = 0) out vec2 outWhere;

void main() {
    vec2 middle = (gl_FragCoord.xy - 1.0) * float(WIDE_DOTS), size = vec2(textureSize(depthTex, 0)), all_ = vec2(0.0);
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 6; ++x) {
            vec2 k = vec2(x, y) - 2.5, w = 3.0 - abs(k);
            all_ += w.x * w.y * textureLod(depthTex, (middle + 2.0 * k) / size, 0.0).xw;  // between four dots
        }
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
    outWhere = vec2(all_.y > 1e-3 ? all_.x / all_.y : 0.0, discs + (rim ? RIM_NEAR : 0.0));
}

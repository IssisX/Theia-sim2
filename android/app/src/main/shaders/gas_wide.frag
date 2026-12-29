#version 460
// Gas that is spread out wide: after two stars have merged thousands of such particles lie over each other at every dot, and nearly all
// the work was theirs. Nothing about them needs every dot, so they are drawn into a picture with dots WIDE_DOTS times as large. It has
// three parts side by side: all of them, for where nothing else is, then what of them is before the nearest of the rest of the gas, and
// what is before the farthest, where that is much farther away, see gas_where.frag. All gas of a whole star that is near enough is drawn
// like this too. Its rim does need every dot: here it ends between two of the larger ones, and gas_lay_each.frag makes it sharp.
#include "gas_light.glsl"
layout(set = 1, binding = 7) uniform sampler2D where_;
layout(push_constant) uniform Pass { vec4 place; uint before; } pc;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outDepth;
layout(location = 2) out vec4 outHome;

void main() {
    vec4 here = texelFetch(where_, ivec2(gl_FragCoord.xy) - ivec2(int(pc.before) * textureSize(where_, 0).x, 0), 0);
    vec2 lies = vec2(vHome.w, vCalm.w);  // how far away, and how much its light falls off toward the rim
    float before = 1.0;
    if (pc.before != 0u) {
        if (here.w == 0.0 || (pc.before == 2u && here.y == 0.0)) discard;
        before = clamp(0.5 + (here.x + (pc.before == 2u ? here.y : 0.0) - vHome.w) / (0.25 * vCalm.y), 0.0, 1.0);
        if (before <= 0.0) discard;
        if (pc.before == 2u) {
            lies.x = clamp((vHome.w - here.x) / here.y, 0.0, 1.0);  // from the nearest to the farthest, and that squared
            lies.y = lies.x * lies.x;
        }
    }
    vec2 away = besideDisc(vRay, vRim.x);
    vec3 light;
    float alpha = before * gasHere(away, vCalm.z > 0.0 ? ((uint(here.z) & uint(vCalm.z)) != 0u ? 1.0 : 0.0) : endsHere(away), light);
    outColor = vec4(light * alpha, alpha);
    outDepth = vec4(lies * alpha, 0.0, alpha);
    outHome = vec4(vHome.xyz * alpha, alpha);
}

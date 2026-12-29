#version 460
// Gas that is spread out wide: after two stars have merged thousands of such particles lie over each other at every dot, and nearly all
// the work was theirs. Nothing about them needs every dot, so they are drawn into a picture with dots WIDE_DOTS times as large. It has
// three parts side by side: all of them, for where nothing else is, and for where the rest of the gas is, what of them is before the
// nearer and before the farther of its two depths there, see gas_where.frag and gas_lay.frag. All gas of a whole star that is near enough
// is drawn like this too. Its rim does need every dot: here it ends between two of the larger ones, and gas_lay_rim.frag makes it sharp.
#include "gas_light.glsl"
layout(set = 1, binding = 7) uniform sampler2D where_;
layout(push_constant) uniform Pass { vec4 place; uint before; } pc;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outDepth;
layout(location = 2) out vec4 outHome;

void main() {
    vec4 here = texelFetch(where_, ivec2(gl_FragCoord.xy) - ivec2(int(pc.before) * textureSize(where_, 0).x, 0), 0);
    float before = 1.0;
    if (pc.before != 0u) {
        before = here.w * clamp(0.5 + ((pc.before == 1u ? here.x : here.y) - vHome.w) / (0.25 * vCalm.y), 0.0, 1.0);
        if (before <= 0.0) discard;
    }
    vec2 away = besideDisc(vRay, vRim.x);
    vec3 light;
    float alpha = before * gasHere(away, vCalm.z > 0.0 ? ((uint(here.z) & uint(vCalm.z)) != 0u ? 1.0 : 0.0) : endsHere(away), light);
    outColor = vec4(light * alpha, alpha);
    outDepth = vec4(vHome.w * alpha, vCalm.w * alpha, 0.0, alpha);  // and how much its light falls off toward the rim
    outHome = vec4(vHome.xyz * alpha, alpha);
}

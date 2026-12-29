// Lays the picture of the wide gas over that of the rest, see gas_lay.frag.
#include "particle.glsl"
layout(set = 1, binding = 7) uniform sampler2D where_;      // see gas_where.frag
layout(set = 1, binding = 8) uniform sampler2D wideColor;   // see gas_wide.frag, as the other two
layout(set = 1, binding = 9) uniform sampler2D wideDepth;
layout(set = 1, binding = 10) uniform sampler2D wideHome;
layout(set = 1, binding = 11) uniform sampler2D ownTex;     // see gas_keep.frag
layout(push_constant) uniform Pass { vec4 place; uint before; } pc;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outDepth;
layout(location = 2) out vec4 outHome;

// How far away the gas of this dot is that needs every dot. Leaves out dots that this pass adds nothing to.
float ownDepth() {
    vec2 own = texelFetch(ownTex, ivec2(gl_FragCoord.xy), 0).xy;
    if (pc.before != 0u ? own.y <= 0.0 : own.y > 0.999) discard;
    return own.x / max(own.y, 1e-6);
}
// Where such a depth is between the two of gas_where.frag, which come times how much of them is there.
float between(vec4 where, float depth) { return clamp((depth * where.w - where.x) / max(where.y - where.x, 1e-6), 0.0, 1.0); }

void lay(vec4 color, float depth, vec3 home) {
    if (color.a <= 0.0) discard;
    outColor = color;
    outDepth = vec4(depth, 0.0, 0.0, color.a);
    outHome = vec4(home, color.a);
}

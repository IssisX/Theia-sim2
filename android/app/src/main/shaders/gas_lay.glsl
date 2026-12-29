// Lays the picture of the wide gas over that of the rest, see gas_lay.frag.
#include "particle.glsl"
layout(set = 1, binding = 7) uniform sampler2D where_;      // see gas_where.frag
layout(set = 1, binding = 8) uniform sampler2D wideColor;   // see gas_wide.frag, as the other two
layout(set = 1, binding = 9) uniform sampler2D wideDepth;
layout(set = 1, binding = 10) uniform sampler2D wideHome;
layout(push_constant) uniform Pass { vec4 place; uint before; } pc;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outDepth;
layout(location = 2) out vec4 outHome;

void lay(vec4 color, float depth, vec3 home) {
    if (color.a <= 0.0) discard;
    outColor = color;
    outDepth = vec4(depth, 0.0, 0.0, color.a);
    outHome = vec4(home, color.a);
}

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

// The gas of this dot that needs every dot, see gas_keep.frag. Leaves out dots that this pass adds nothing to.
vec4 ownGas() {
    vec4 own = texelFetch(ownTex, ivec2(gl_FragCoord.xy), 0);
    if (pc.before != 0u ? own.y <= 0.0 : own.y > 0.999) discard;
    return own;
}

// Between the larger dots goes a smooth curve through the three nearest along each side (a quadratic B-spline). Four looks between dots are
// enough for that: `a` and `b` in dots, and how much each counts.
struct Curve { vec2 a, b; vec4 share; };
Curve curveAt(vec2 at) {
    vec2 middle = floor(at) + 0.5, f = at - middle, first = 0.5 * (0.5 - f) * (0.5 - f), half_ = 0.375 - 0.5 * f * f, last = 0.5 * (0.5 + f) * (0.5 + f);
    vec2 low = first + half_, high = half_ + last;
    return Curve(middle - 1.0 + half_ / low, middle + last / high, vec4(low.x * low.y, high.x * low.y, low.x * high.y, high.x * high.y));
}
#define LAID(from, c, size) (textureLod(from, c.a / size, 0.0) * c.share.x + textureLod(from, vec2(c.b.x, c.a.y) / size, 0.0) * c.share.y + \
                             textureLod(from, vec2(c.a.x, c.b.y) / size, 0.0) * c.share.z + textureLod(from, c.b / size, 0.0) * c.share.w)

// If each of the larger dots has to be looked at on its own, see gas_lay_each.frag.
bool oneByOne(vec2 at, Curve c) {
    return texelFetch(where_, ivec2(at), 0).z >= RIM_NEAR || (pc.before != 0u && LAID(where_, c, vec2(textureSize(where_, 0))).y > 0.0);
}

void lay(vec4 color, float depth, vec3 home) {
    if (color.a <= 0.0) discard;
    outColor = color;
    outDepth = vec4(depth, 0.0, 0.0, color.a);
    outHome = vec4(home, color.a);
}

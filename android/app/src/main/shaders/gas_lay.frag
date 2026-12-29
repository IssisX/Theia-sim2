#version 460
// Lays the picture of the wide gas over that of the rest: where that covers a dot, by what of the wide gas is before it, and all of the
// wide gas where it does not, see gas_wide.frag. Some dots are left to gas_lay_each.frag.
#include "gas_lay.glsl"

void main() {
    vec2 at = gl_FragCoord.xy / float(WIDE_DOTS) + 1.0, size = vec2(textureSize(wideColor, 0));
    Curve c = curveAt(at);
    ownGas();
    if (oneByOne(at, c)) discard;
    c.a.x += float(pc.before) * size.x / float(WIDE_PARTS);
    c.b.x += float(pc.before) * size.x / float(WIDE_PARTS);
    lay(LAID(wideColor, c, size), LAID(wideDepth, c, size).r, LAID(wideHome, c, size).rgb);
}

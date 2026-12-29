#version 460
// Lays the picture of the wide gas over that of the rest: where that covers a dot, by what of the wide gas is before it, and all of the
// wide gas where it does not, see gas_wide.frag. Between the larger dots goes a smooth curve through the three nearest along each side
// (a quadratic B-spline). Four looks between dots are enough for that. Dots near the rim of a star are left to gas_lay_rim.frag.
#include "gas_lay.glsl"

void main() {
    vec2 at = gl_FragCoord.xy / float(WIDE_DOTS) + 1.0, middle = floor(at) + 0.5, f = at - middle, size = vec2(textureSize(wideColor, 0));
    if (texelFetch(where_, ivec2(at), 0).y >= RIM_NEAR) discard;
    vec2 first = 0.5 * (0.5 - f) * (0.5 - f), half_ = 0.375 - 0.5 * f * f, last = 0.5 * (0.5 + f) * (0.5 + f), low = first + half_, high = half_ + last;
    if (pc.before != 0u) middle.x += 0.5 * size.x;
    vec2 a = (middle - 1.0 + half_ / low) / size, b = (middle + last / high) / size;
    vec4 share = vec4(low.x * low.y, high.x * low.y, low.x * high.y, high.x * high.y);
#define LAID(from) (textureLod(from, a, 0.0) * share.x + textureLod(from, vec2(b.x, a.y), 0.0) * share.y + textureLod(from, vec2(a.x, b.y), 0.0) * share.z + textureLod(from, b, 0.0) * share.w)
    lay(LAID(wideColor), LAID(wideDepth).r, LAID(wideHome).rgb);
}

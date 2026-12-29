#version 460
// Lays the picture of the wide gas over that of the rest: where that covers a dot, by what of the wide gas is before it, and all of the
// wide gas where it does not, see gas_wide.frag. What is before a dot is between what is before the nearer and before the farther of the
// two depths around it. Between the larger dots goes a smooth curve through the three nearest along each side (a quadratic B-spline).
// Four looks between dots are enough for that. Dots near the rim of a star are left to gas_lay_rim.frag.
#include "gas_lay.glsl"

void main() {
    vec2 at = gl_FragCoord.xy / float(WIDE_DOTS) + 1.0, middle = floor(at) + 0.5, f = at - middle, size = vec2(textureSize(where_, 0));
    float own = ownDepth();
    if (texelFetch(where_, ivec2(at), 0).z >= RIM_NEAR) discard;
    vec2 first = 0.5 * (0.5 - f) * (0.5 - f), half_ = 0.375 - 0.5 * f * f, last = 0.5 * (0.5 + f) * (0.5 + f), low = first + half_, high = half_ + last;
    vec2 a = (middle - 1.0 + half_ / low) / size, b = (middle + last / high) / size;
    vec4 share = vec4(low.x * low.y, high.x * low.y, low.x * high.y, high.x * high.y);
#define LAID(from) (textureLod(from, a, 0.0) * share.x + textureLod(from, vec2(b.x, a.y), 0.0) * share.y + textureLod(from, vec2(a.x, b.y), 0.0) * share.z + textureLod(from, b, 0.0) * share.w)
    vec4 where = LAID(where_);
    a.x = (a.x + float(pc.before)) / float(WIDE_PARTS);
    b.x = (b.x + float(pc.before)) / float(WIDE_PARTS);
    vec4 color = LAID(wideColor), home = LAID(wideHome);
    float depth = LAID(wideDepth).r;
    if (pc.before != 0u) {
        float t = between(where, own);
        a.x += 1.0 / float(WIDE_PARTS);
        b.x += 1.0 / float(WIDE_PARTS);
        color = mix(color, LAID(wideColor), t);
        depth = mix(depth, LAID(wideDepth).r, t);
        home = mix(home, LAID(wideHome), t);
    }
    lay(color, depth, home.rgb);
}

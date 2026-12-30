#version 460
// The first level of the glow around the stars of galaxies, which fuzziness lays over them: all of their light, evenly blurred.
#include "render_common.glsl"
layout(set = 1, binding = 2) uniform sampler2D lightTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

void main() {
    // Four looks between dots take in all that is there.
    vec2 beside = 0.25 * vec2(dFdx(vUv.x), dFdy(vUv.y));
    vec3 c = vec3(0.0);
    for (int k = 0; k < 4; ++k) c += 0.25 * textureLod(lightTex, vUv + beside * vec2(k < 2 ? -1.0 : 1.0, (k & 1) == 0 ? -1.0 : 1.0), 0.0).rgb;
    outColor = vec4(whole(c), 1.0);
}

#version 460
// What is bright enough in the picture of a scene with stars to shine around itself: the first level of the bloom. Not the sky.
#include "render_common.glsl"
layout(set = 1, binding = 4) uniform sampler2D nearTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

void main() {
    // Four looks between dots take in most of what is there.
    vec2 beside = 0.25 * vec2(dFdx(vUv.x), dFdy(vUv.y));
    vec3 c = vec3(0.0);
    for (int k = 0; k < 4; ++k) c += 0.25 * textureLod(nearTex, vUv + beside * vec2(k < 2 ? -1.0 : 1.0, (k & 1) == 0 ? -1.0 : 1.0), 0.0).rgb;
    float l = max(c.r, max(c.g, c.b));
    outColor = vec4(whole(c * (l * l / (l * l + 1.21) / (1.0 + 0.35 * max(l - 4.0, 0.0)) * fr.quality.z)), 1.0);
}

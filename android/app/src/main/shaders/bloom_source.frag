#version 460
// First bloom level while hard balls are in the picture: what the balls and the glow add up to.
#include "render_common.glsl"
#include "balls.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

vec3 fetch(vec2 uv) {
    vec3 c = ballLayers(uv).rgb;
    if (fr.quality.y > 0.0) c = mix(c, textureLod(sceneTex, uv, 0.0).rgb, fr.quality.y);
    float l = max(c.r, max(c.g, c.b));
    c *= l * l / (l * l + 1.21);
    return c / (1.0 + 0.35 * max(l - 4.0, 0.0));
}
void main() {
    vec2 d = vec2(dFdx(vUv.x), dFdy(vUv.y)) * 0.25;
    outColor = vec4((fetch(vUv + d * vec2(-1, -1)) + fetch(vUv + d * vec2(1, -1)) + fetch(vUv + d * vec2(-1, 1)) +
                     fetch(vUv + d)) * 0.25, 1.0);
}

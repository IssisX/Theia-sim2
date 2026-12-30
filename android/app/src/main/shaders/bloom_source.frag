#version 460
// First bloom level while hard balls or shocks are in the picture: what all of them add up to.
#include "particle.glsl"
#include "balls.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 12) uniform sampler2D frontTex;
layout(set = 1, binding = 13) uniform sampler2D vaporTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

vec3 fetch(vec2 uv) {
    vec3 c = vec3(0.0);
    if (fr.quality.z > 0.0) {
        if (fr.quality.y < 1.0) c = ballLayers(uv).rgb;
        if (fr.quality.y > 0.0) {
            vec4 scene = textureLod(sceneTex, uv, 0.0);
            c = c * hardShare(fr.quality.y, scene.a) + scene.rgb * fr.quality.y;
        }
        if (fr.vapor.x > 0.0) {
            vec4 vapor = textureLod(vaporTex, uv, 0.0);
            c = c * vapor.a + vapor.rgb;
        }
        float l = max(c.r, max(c.g, c.b));
        c *= l * l / (l * l + 1.21) / (1.0 + 0.35 * max(l - 4.0, 0.0)) * fr.quality.z;
    }
    if (frontsDrawn()) c += 1.5 * frontShown(textureLod(frontTex, uv, 0.0).rgb);
    return whole(c);
}
void main() {
    vec2 d = vec2(dFdx(vUv.x), dFdy(vUv.y)) * 0.25;
    outColor = vec4((fetch(vUv + d * vec2(-1, -1)) + fetch(vUv + d * vec2(1, -1)) + fetch(vUv + d * vec2(-1, 1)) +
                     fetch(vUv + d)) * 0.25, 1.0);
}

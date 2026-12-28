#version 460
// What is bright enough in the picture of a scene with stars to shine around itself: the first level of the bloom.
#include "space.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 c = vec3(0.0);
    if (fr.quality.z > 0.0) {
        c = lightAt(vUv, false);
        float l = max(c.r, max(c.g, c.b));
        c *= l * l / (l * l + 1.21) / (1.0 + 0.35 * max(l - 4.0, 0.0)) * fr.quality.z;
    }
    if (frontsDrawn()) c += 3.0 * textureLod(frontTex, vUv, 0.0).rgb;
    outColor = vec4(whole(c), 1.0);
}

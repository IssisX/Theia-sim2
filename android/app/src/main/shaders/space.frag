#version 460
// The picture of a scene with stars, and the shine around what is bright in it.
#include "space.glsl"
#include "tone.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 color = lightAt(vUv, true);
    if (frontsDrawn()) color = color * fr.shock.w + textureLod(frontTex, vUv, 0.0).rgb;
    if (fr.quality.z > 0.0 || frontsDrawn()) color += textureLod(bloomTex, vUv, 0.0).rgb * fr.output_.w;
    if (color == vec3(0.0)) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    outColor = vec4(shownAs(color, fr.mode.x != VIEW_THERMAL, gl_FragCoord.xy), 1.0);
}

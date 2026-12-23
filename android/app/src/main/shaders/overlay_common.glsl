#include "render_common.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;

// How much of an overlay at view depth z survives the matter in front of it.
float visibility(float z) {
    vec2 uv = gl_FragCoord.xy / fr.output_.xy;
    float opacity = texture(sceneTex, uv).a;
    if (opacity < 1e-3 || z <= texture(depthTex, uv).r / opacity) return 1.0;
    return 1.0 - opacity;
}

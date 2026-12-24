#include "render_common.glsl"
#include "balls.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;

// How much of an overlay at view depth z survives the matter in front of it.
float visibility(float z) {
    vec2 uv = gl_FragCoord.xy / fr.output_.xy;
    float balls = 1.0, splats = 1.0;
    if (fr.quality.y < 1.0 && z * ballDepth(uv) > fr.range.x) balls = 0.0;
    if (fr.quality.y > 0.0) {
        float opacity = textureLod(sceneTex, uv, 0.0).a;
        if (opacity >= 1e-3 && z > textureLod(depthTex, uv, 0.0).r / opacity) splats = 1.0 - opacity;
    }
    return mix(balls, splats, fr.quality.y);
}

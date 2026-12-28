#version 460
// Rock swallows the light of a shock on its way out.
#include "render_common.glsl"
#include "balls.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(location = 0) in vec4 vAt;
layout(location = 1) flat in vec4 vLight;
layout(location = 2) flat in vec3 vStreak;
layout(location = 0) out vec4 outColor;  // light, and how much of the front the ray meets

void main() {
    float back = clamp(vAt.x, 0.0, vStreak.y);
    float t = 1.0 - (vAt.x - back) * (vAt.x - back) - vAt.y * vAt.y;
    if (t <= 0.0) discard;
    float cover = 0.0, soft = fr.quality.y;
    if (soft < 1.0) {
        float d = ballDepth(vAt.zw);
        if (d > 0.0) cover = max(vLight.w - fr.range.x / d, 0.0) * (1.0 - soft);
    }
    if (soft > 0.0) {
        float opacity = textureLod(sceneTex, vAt.zw, 0.0).a;
        if (opacity > 1e-3) cover += max(vLight.w - textureLod(depthTex, vAt.zw, 0.0).r / opacity, 0.0) * opacity * soft;
    }
    float w = t * t * t * exp(-vStreak.z * cover);
    vec3 light = vLight.rgb;
    if (vStreak.y > 0.0) {  // it cools down toward its end
        float cool = min(back / vStreak.y, 1.0);  // x / x may be more than 1 on a phone
        w *= pow(1.0 - cool, 1.5);
        light *= mix(vec3(1.0), vec3(1.0, 0.40, 0.16), cool);
    }
    outColor = vec4(light, vStreak.x) * w;
}

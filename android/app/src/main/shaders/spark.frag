#version 460
// One spark: a small ball that glows, with a rim that ends within a dot. While the picture is exposed it flies on, and leaves a tail.
#include "render_common.glsl"
layout(location = 0) in vec2 vAt;
layout(location = 1) flat in vec4 vLight;
layout(location = 2) flat in vec3 vWay;
layout(location = 3) in vec2 vShade;
layout(location = 0) out vec4 outColor;   // premultiplied light, opacity
layout(location = 1) out vec4 outDepth;   // premultiplied view depth (alpha only drives the blend)

void main() {
    bool heat = fr.mode.x == VIEW_THERMAL;
    float along = clamp(vAt.x, -vWay.x, vWay.x), tail = 0.5 - 0.5 * along / max(vWay.x, 1e-3);  // 0 at its head, 1 where the tail ends
    tail *= min(vWay.x / vLight.w, 1.0);
    float size = vLight.w * (1.0 - 0.6 * tail), far = length(vec2(vAt.x - along, vAt.y));
    float alpha = vWay.z * clamp((size - far + 0.5) / max((1.0 - fr.spark.x) * size, 1.0), 0.0, 1.0) * clamp(8.3 * dot(vShade, vShade) - 7.8, 0.0, 1.0);  // no light gets out of a black hole
    if (alpha <= 0.0) discard;
    float in_ = min(far / size, 1.0), facing = sqrt(1.0 - in_ * in_);
    vec3 light = vLight.rgb;
    float hides = 1.0;
    if (heat) {
        // It glows, and lets through what is behind it.
        light *= (0.5 + 0.9 * facing) * mix(1.5, 0.04, sqrt(tail));
        hides = mix(0.80, 0.0, sqrt(tail));
    } else {
        light *= mix(vec3(0.55, 0.42, 0.34), vec3(1.25), facing) * mix(1.0, 0.6, tail);
    }
    outColor = vec4(light * alpha, alpha * hides);
    outDepth = vec4(vWay.y * alpha * hides, 0.0, 0.0, alpha * hides);
}

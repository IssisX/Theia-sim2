#version 460
#include "render_common.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec4 vGlow;
layout(location = 2) flat in vec4 vHome;
layout(location = 3) in vec2 vShade;
layout(location = 0) out vec4 outColor;   // premultiplied HDR radiance, opacity
layout(location = 1) out vec4 outDepth;   // premultiplied view depth (alpha only drives the blend)
layout(location = 2) out vec4 outHome;    // premultiplied, where in its star it was at first

void main() {
    float t = 1.0 - dot(vUv, vUv);
    if (t <= 0.0) discard;
    float t2 = t * t;
    float alpha = 1.0 - exp(-vGlow.w * t2 * t2 * t2);  // kernel column density, 3 % fit
    alpha *= smoothstep(0.97, 1.03, length(vShade));   // no light gets out of a black hole
    if (alpha < SPLAT_CUTOFF) discard;
    outColor = vec4(vGlow.rgb * alpha, alpha);
    outDepth = vec4(vHome.w * alpha, 0.0, 0.0, alpha);
    outHome = vec4(vHome.xyz * alpha, alpha);
}

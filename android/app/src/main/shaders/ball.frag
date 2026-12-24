#version 460
// An opaque lit sphere with its true depth. Depth is near / view depth: 1 at the near plane, 0 far away.
#include "render_common.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec4 vGlow;
layout(location = 2) flat in vec4 vCrust;
layout(location = 3) flat in vec4 vBody;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;  // only for the liquid skin, which is lit as a whole later
layout(depth_less) out float gl_FragDepth;

void main() {
    float t = 1.0 - dot(vUv, vUv);
    if (t <= 0.0) discard;
    vec3 n = vec3(vUv, sqrt(t));
    gl_FragDepth = fr.range.x / (vGlow.w - vCrust.w * n.z);

    vec3 sun = vec3(dot(fr.sun.xyz, fr.camRight.xyz), dot(fr.sun.xyz, fr.camUp.xyz), -dot(fr.sun.xyz, fr.camForward.xyz));
    // Contact shading: the part of a ball that points into its body lies in the gap between neighbors.
    float gap = mix(1.0, smoothstep(-0.25, 0.85, dot(n, vBody.xyz)), 0.72 * vBody.w);
    float lit = max(dot(n, sun), 0.0) * mix(1.0, smoothstep(-0.25, 0.45, dot(vBody.xyz, sun)), vBody.w);
    gap *= mix(1.0, 0.62 + 0.42 * max(vBody.z, 0.0), vBody.w);  // rounds the body as a whole
    vec3 c;
    if (fr.mode.x == VIEW_THERMAL) {
        float sheen = pow(max(dot(n, normalize(sun + vec3(0.0, 0.0, 1.0))), 0.0), 40.0);
        c = vGlow.rgb * (0.30 + 0.80 * n.z * n.z) + vCrust.rgb * (0.22 + 1.4 * lit + 0.9 * sheen * lit);
    } else {
        c = vGlow.rgb * (0.34 + 0.72 * lit);
    }
    outColor = vec4(c * gap, 1.0);
    outGlow = vec4(vGlow.rgb, 1.0);
}

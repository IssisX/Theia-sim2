#version 460
// An opaque lit sphere with its true depth. Depth is near / view depth: 1 at the near plane, 0 far away.
#include "particle.glsl"
#include "light.glsl"
layout(location = 0) in vec3 vAt;
layout(location = 1) flat in vec4 vGlow;
layout(location = 2) flat in vec4 vCrust;
layout(location = 3) flat in vec4 vBody;
layout(location = 4) flat in vec4 vCenter;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;  // only for the liquid skin, which is lit as a whole later
layout(depth_less) out float gl_FragDepth;

// Where the ray through this pixel meets a ball that is flattened along the normal of its body.
bool plate(out vec3 at, out vec3 n) {
    vec3 ray = normalize(vAt), axis = vBody.xyz;
    float k = vCenter.w - 1.0;
    vec3 o = -vCenter.xyz - axis * (dot(vCenter.xyz, axis) * k), d = ray + axis * (dot(ray, axis) * k);
    float a = dot(d, d), b = dot(o, d), size = plateSize(vCrust.w, vCenter.w);
    float disc = b * b - a * (dot(o, o) - size * size);
    float t = (-b - sqrt(max(disc, 0.0))) / a;
    if (disc <= 0.0 || t <= 0.0) return false;
    at = ray * t;
    n = o + d * t;
    n = normalize(n + axis * (dot(n, axis) * k));
    return true;
}

void main() {
    vec3 n, at;
    if (grounded()) {
        if (!plate(at, n)) discard;
        gl_FragDepth = fr.range.x / max(-at.z, fr.range.x);
    } else {
        float t = 1.0 - dot(vAt.xy, vAt.xy);
        if (t <= 0.0) discard;
        n = vec3(vAt.xy, sqrt(t));
        gl_FragDepth = fr.range.x / (vGlow.w - vCrust.w * n.z);
    }

    vec3 sun = vec3(dot(fr.sun.xyz, fr.camRight.xyz), dot(fr.sun.xyz, fr.camUp.xyz), -dot(fr.sun.xyz, fr.camForward.xyz));
    // Contact shading: the part of a ball that points into its body lies in the gap between neighbors.
    float gap = mix(1.0, smoothstep(-0.25, 0.85, dot(n, vBody.xyz)), 0.72 * vBody.w);
    float lit = max(dot(n, sun), 0.0) * mix(1.0, smoothstep(-0.25, 0.45, dot(vBody.xyz, sun)), vBody.w);
    gap *= mix(1.0, 0.62 + 0.42 * max(vBody.z, 0.0), vBody.w);  // rounds the body as a whole
    float even = 0.22 * nightLight(), open_ = 1.0;
    if (grounded()) {
        if (lit > 0.0) open_ = sunAt(fr.camPos.xyz + fr.camRight.xyz * at.x + fr.camUp.xyz * at.y - fr.camForward.xyz * at.z);
        even *= fr.groundLook.z;
        open_ *= 1.0 + 0.8 * fr.groundLook.y;  // the eye is used to the dark sky
        lit *= open_;
    }
    vec3 c;
    if (fr.mode.x == VIEW_THERMAL) {
        float sheen = pow(max(dot(n, normalize(sun + vec3(0.0, 0.0, 1.0))), 0.0), 40.0);
        c = vGlow.rgb * (0.30 + 0.80 * n.z * n.z) + vCrust.rgb * (even + 1.4 * lit + 0.9 * sheen * lit);
    } else {
        c = vGlow.rgb * (0.34 + 0.72 * lit);
    }
    outColor = vec4(c * gap, 1.0);
    vec3 own = vGlow.rgb;
    if (fr.mode.x == VIEW_THERMAL && (fr.mode.y & LOOK_LIQUID) != 0u) {
        float body = mix(0.4, max(dot(vBody.xyz, sun), 0.0), vBody.w) * open_;
        own += vCrust.rgb * (max(1.0 - CRUST_DARKEST * CRUST_GREEN / max(vCrust.g, 1e-4), 0.0) * (even + 1.5 * body));
    }
    outGlow = vec4(own, 1.0);
}

#version 460
#include "render_common.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec4 vEmission;
layout(location = 2) flat in vec4 vAlbedo;
layout(location = 3) flat in vec4 vNormal;
layout(location = 0) out vec4 outColor;  // premultiplied HDR radiance, opacity
layout(location = 1) out vec4 outDepth;  // premultiplied view depth (alpha only drives the blend)
layout(location = 2) out vec4 outNormal; // premultiplied view-space normal of the front-most condensed surface

void main() {
    float t = 1.0 - dot(vUv, vUv);
    if (t <= 0.0) discard;
    float t2 = t * t;
    float alpha = 1.0 - exp(-vEmission.w * t2 * t2 * t2);  // kernel column density, 3 % fit
    if (alpha < SPLAT_CUTOFF) discard;

    outColor = vec4((vEmission.rgb + vAlbedo.rgb) * alpha, alpha);
    outDepth = vec4(vAlbedo.w * alpha, 0.0, 0.0, alpha);

    // The body itself stays translucent, but its surface is resolved as if opaque so the
    // composite can light it. A little per-splat relief keeps the crust from looking airbrushed.
    vec3 n = normalize(vNormal.xyz * 1.7 + vec3(vUv, sqrt(t)) * 0.55);
    float solid = vNormal.w * (1.0 - exp(-14.0 * vEmission.w * t2 * t2));
    float cover = max(solid, alpha);
    outNormal = vec4(n * solid, cover);
}

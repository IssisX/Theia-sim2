#version 460
// Each listed particle becomes a camera-facing square around an opaque sphere. The square sits at
// the sphere's nearest point, so hidden balls fail the depth test before they are shaded.
#include "particle_color.glsl"
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };

layout(location = 0) out vec2 vUv;
layout(location = 1) flat out vec4 vGlow;     // light of its own (data views: paint), view depth of the center
layout(location = 2) flat out vec4 vCrust;    // sunlit color, radius
layout(location = 3) flat out vec4 vBody;     // view-space normal of the body it is part of, weight

void main() {
    RenderParticle p = part[visible[uint(gl_VertexIndex) >> 2]];
    vUv = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    Look l = unpackLook(p);
    float z = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz);

    // Balls below a pixel stay a pixel wide and dim instead of flickering.
    float pixel = z * 2.0 / (fr.camPos.w * fr.target.y);
    float real = ballRadius(l.rho, l.iron), r = max(real, 0.8 * pixel);
    float dim = real / r;

    vec3 glow, crust = vec3(0.0);
    if (fr.mode.x == VIEW_THERMAL) {
        glow = thermalGlow(l).rgb * shockGain(l);
        glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));  // white-hot balls keep their shape
        crust = l.iron ? vec3(0.050, 0.075, 0.090) : vec3(0.105, 0.074, 0.058);
    } else {
        glow = dataColor(p, l);
    }
    vGlow = vec4(markColor(glow, l) * dim, z);
    vCrust = vec4(crust * dim, r);

    vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w));
    vBody = vec4(dot(n, fr.camRight.xyz), dot(n, fr.camUp.xyz), -dot(n, fr.camForward.xyz),
                 condensedShare(l.rho) * smoothstep(0.12, 0.32, l.surface));  // deeper down the normal is noise

    // The balls on a cut lie in a flat face, wherever the surface of their body is.
    if (cutOpen() && aboveCut(p.posH.xyz) > -1.6 * r)
        vBody = vec4(fr.camRight.z, fr.camUp.z, -fr.camForward.z, condensedShare(l.rho));

    vec3 world = p.posH.xyz + (fr.camRight.xyz * vUv.x + fr.camUp.xyz * vUv.y) * r;
    gl_Position = fr.viewProj * vec4(world, 1.0);
    gl_Position.z = gl_Position.w * min(fr.range.x / max(z - r, 1e-6), 1.0);
}

#version 460
#include "particle.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec4 vGlow;
layout(location = 2) flat in vec4 vHome;
layout(location = 3) in vec2 vShade;
layout(location = 4) flat in vec3 vMore;
layout(location = 5) in vec4 vRay;
layout(location = 6) flat in vec4 vRim;
layout(location = 7) flat in float vCalm;
layout(location = 0) out vec4 outColor;   // premultiplied HDR radiance, opacity
layout(location = 1) out vec4 outDepth;   // premultiplied view depth (alpha only drives the blend)
layout(location = 2) out vec4 outHome;    // premultiplied, where in its star it was at first

void main() {
    float t = 1.0 - dot(vUv, vUv);
    if (t <= 0.0) discard;
    // The disc of a star has a sharp rim. Up to there nothing shines through it, beyond that there is nothing of it. `away`:
    // how far beside its middle one looks, squared, in radii of the disc. It ends within a dot, however much gas is there.
    float t2 = t * t, aside = dot(vRay.xy, vRay.xy), all_ = aside + vRay.z * vRay.z, away = vRim.x * aside / all_, out_ = away;
    if (cutOpen()) {
        // Nor is there anything of the half that is taken away: where the way through the star lies above the plane of the cut
        // and meets that beyond the rim.
        float top = aboveCut(fr.camPos.xyz), fall = top - vRay.w, to = top / (fall + (fall < 0.0 ? -1e-9 : 1e-9));
        if (top * all_ > vRay.z * fall) out_ = max(away, vRim.x * (1.0 - 2.0 * to * vRay.z + to * to * all_));
    }
    float ends = clamp(12.0 * out_ - 5.0, 1.0, 7.0) * exp2(min(vRim.y * (1.0 - out_) - 4.3, 0.0));
    // Kernel column density, 3 % fit. It fades to nothing where the quad ends, see gas.vert.
    float alpha = 1.0 - SPLAT_CUTOFF - exp(-vGlow.w * t2 * t2 * t2 * mix(1.0, ends, vCalm));
    alpha *= clamp(8.3 * dot(vShade, vShade) - 7.8, 0.0, 1.0);   // no light gets out of a black hole
    if (alpha <= 0.0) discard;
    // Toward the rim one looks through less of it, into cooler gas that lies higher. That of a hot star is still white there.
    vec3 light = vGlow.rgb + vMore * exp2(vec3(0.5, vRim.zw) * log2(max(1.0 - away, 1e-4)));
    outColor = vec4(light * alpha, alpha);
    outDepth = vec4(vHome.w * alpha, 0.0, 0.0, alpha);
    outHome = vec4(vHome.xyz * alpha, alpha);
}

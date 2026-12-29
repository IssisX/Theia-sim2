// The gas of one particle at one dot, from what gas.vert says about it. Leaves out what adds nothing.
#include "particle.glsl"
#include "gas_rim.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec4 vGlow;
layout(location = 2) flat in vec4 vHome;
layout(location = 3) in vec2 vShade;
layout(location = 4) flat in vec4 vMore;
layout(location = 5) in vec4 vRay;
layout(location = 6) flat in vec4 vRim;
layout(location = 7) flat in vec4 vCalm;

// The disc of a star has a sharp rim. Up to there nothing shines through it, beyond that there is nothing of it. It ends within a dot,
// however much gas is there.
float endsHere(vec2 away) { return exp2(min(vRim.y * (1.0 - away.y) - 4.3, 0.0)); }

// How opaque it is. `away`: see besideDisc(). `there`: what is left of it so near to the rim of its star.
float gasHere(vec2 away, float there, out vec3 light) {
    float t = 1.0 - dot(vUv, vUv);
    if (t <= 0.0) discard;
    float t2 = t * t, ends = clamp(12.0 * away.y - 5.0, 1.0, 7.0) * there;
    // Kernel column density, 3 % fit. It fades to nothing where the quad ends, see quadReach().
    float alpha = 1.0 - SPLAT_CUTOFF - exp(-vGlow.w * t2 * t2 * t2 * mix(1.0, ends, vCalm.x));
    alpha *= clamp(8.3 * dot(vShade, vShade) - 7.8, 0.0, 1.0);   // no light gets out of a black hole
    if (alpha <= 0.0) discard;
    // Toward the rim one looks through less of it, into cooler gas that lies higher. That of a hot star is still white there.
    light = vGlow.rgb + vMore.rgb * exp2(vec3(0.5, vRim.zw) * log2(max(1.0 - away.x, 1e-4)));
    return alpha;
}

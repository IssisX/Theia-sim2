// What a published particle looks like before anyone shades it. Shared by the ball and splat passes.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
#ifndef RAMP_BINDING
#define RAMP_BINDING 3
#endif
layout(std430, set = 0, binding = RAMP_BINDING) readonly buffer RampBlock { vec4 ramp[]; };

#include "look.glsl"

vec3 dataColor(RenderParticle p, Look l) {
    // The crust shows how things turn and where its pieces go. Faintly where brightness has a meaning of its own.
    float crust = l.crust * (l.crust < 0.0 ? 1.0 : 0.5);
    if (fr.mode.x == VIEW_MATERIAL) return fr.materialColor[l.material].rgb * (1.0 + 0.66 * crust);
    crust = 1.0 + 0.3 * crust;
    if (fr.mode.x == VIEW_VELOCITY) return sampleRamp(RAMP_VELOCITY, unpackHalf2x16(p.attr.x).y / (fr.gas.z > 0.0 ? fr.gas.z : RAMP_MAX_SPEED)).rgb * crust;
    return fr.phaseColor[min((p.attr.z >> 4) & 15u, 4u)].rgb * (0.62 + 0.38 * smoothstep(300.0, 9000.0, l.tempK)) * crust;
}

// What a data view paints it with, plain.
vec3 paintOf(RenderParticle p, Look l) {
    return fr.mode.x == VIEW_MATERIAL ? fr.materialColor[l.material].rgb : fr.phaseColor[min((p.attr.z >> 4) & 15u, 4u)].rgb;
}

vec3 markColor(vec3 c, Look l) {
    if (l.escaping && (fr.mode.y & OVERLAY_ESCAPE) != 0u) c = c * 0.5 + vec3(0.10, 0.42, 0.62);
    if (fr.mode.w != 0u && l.clump == fr.mode.w) c = c * 1.25 + vec3(0.03, 0.05, 0.05);
    return c;
}

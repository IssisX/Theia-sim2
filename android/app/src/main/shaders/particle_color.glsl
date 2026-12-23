// What a published particle looks like before anyone shades it. Shared by the ball and splat passes.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };

vec4 sampleRamp(int row, float x) {
    float f = clamp(x, 0.0, 1.0) * float(RAMP_SAMPLES - 1);
    int i = min(int(f), RAMP_SAMPLES - 2);
    return mix(ramp[row * RAMP_SAMPLES + i], ramp[row * RAMP_SAMPLES + i + 1], f - float(i));
}

struct Look {
    float tempK, rho, heating, surface;
    uint material, clump;
    bool iron, escaping;
};
Look unpackLook(RenderParticle p) {
    vec2 a = unpackHalf2x16(p.attr.x), b = unpackHalf2x16(p.attr.y);
    Look l;
    l.tempK = a.x * 1000.0;
    l.rho = b.x;
    l.heating = b.y;
    l.surface = float((p.attr.z >> 16) & 255u) / 255.0;
    l.material = p.attr.z & 3u;
    l.clump = (p.attr.z >> 8) & 31u;
    l.iron = (p.attr.z & 1u) != 0u;
    l.escaping = (p.attr.z & (1u << 13)) != 0u;
    return l;
}

// Thermal glow; w is the ramp's display intensity on its own.
vec4 thermalGlow(Look l) {
    vec4 bb = sampleRamp(l.iron ? RAMP_IRON : RAMP_BLACKBODY, l.tempK / RAMP_MAX_KELVIN);
    return vec4(bb.rgb * bb.w, bb.w);
}
// Freshly shocked matter outshines its surroundings while the front passes.
float shockGain(Look l) { return 1.0 + 1.5 * clamp(l.heating * 0.35, 0.0, 1.5); }

vec3 dataColor(RenderParticle p, Look l) {
    if (fr.mode.x == VIEW_VELOCITY) return sampleRamp(RAMP_VELOCITY, unpackHalf2x16(p.attr.x).y / RAMP_MAX_SPEED).rgb;
    if (fr.mode.x == VIEW_MATERIAL) return fr.materialColor[l.material].rgb;
    return fr.phaseColor[min((p.attr.z >> 4) & 15u, 4u)].rgb * (0.62 + 0.38 * smoothstep(300.0, 9000.0, l.tempK));
}

vec3 markColor(vec3 c, Look l) {
    if (l.escaping && (fr.mode.y & OVERLAY_ESCAPE) != 0u) c = c * 0.5 + vec3(0.10, 0.42, 0.62);
    if (fr.mode.w != 0u && l.clump == fr.mode.w) c = c * 1.25 + vec3(0.03, 0.05, 0.05);
    return c;
}

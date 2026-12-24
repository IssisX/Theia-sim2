// How hot matter glows. Needs `ramp[]` and particle.glsl.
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

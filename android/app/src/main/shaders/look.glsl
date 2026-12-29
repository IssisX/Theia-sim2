// How hot matter glows. Needs `ramp[]` and particle.glsl.
vec4 sampleRamp(int row, float x) {
    float f = clamp(x, 0.0, 1.0) * float(RAMP_SAMPLES - 1);
    int i = min(int(f), RAMP_SAMPLES - 2);
    return mix(ramp[row * RAMP_SAMPLES + i], ramp[row * RAMP_SAMPLES + i + 1], f - float(i));
}

struct Look {
    float tempK, rho, surface;
    uint shock;  // see packShown()
    uint material, clump;
    float crust;  // -1 the darkest, 0 plain matter, 1 a seam, see core/crust.h
    bool iron, escaping, rain;  // rain: its shock comes from falling back to Earth
};
Look unpackLook(RenderParticle p) {
    vec2 a = unpackHalf2x16(p.attr.x);
    Look l;
    l.tempK = a.x * 1000.0;
    l.rho = lowerHalf(p.attr.y);
    l.shock = p.attr.y >> 16;
    l.surface = float((p.attr.z >> 16) & 255u) / 255.0;
    l.material = p.attr.z & 15u;
    l.clump = (p.attr.z >> 8) & 31u;
    l.crust = (float(p.attr.z >> 24) - 128.0) / 127.0;
    l.iron = (p.attr.z & 1u) != 0u;
    l.escaping = (p.attr.z & (1u << 13)) != 0u;
    l.rain = (p.attr.z & (1u << 14)) != 0u;
    return l;
}

// Crust against plain rock: how much of its glow gets out (x), and of the sunlight back (y). Slabs keep the heat in,
// seams let it out, and matter that has melted is plain again.
vec2 crustLight(Look l) {
    float c = l.crust * (1.0 - smoothstep(2400.0, 4200.0, l.tempK));
    return vec2(1.0 + 0.72 * min(c, 0.0) + 2.6 * smoothstep(0.3, 1.0, c), 1.0 + (c < 0.0 ? 0.68 : 0.55) * c);
}

// Thermal glow; w is the ramp's display intensity on its own.
vec4 thermalGlow(Look l) {
    vec4 bb = sampleRamp(l.iron ? RAMP_IRON : RAMP_BLACKBODY, l.tempK / RAMP_MAX_KELVIN);
    return vec4(bb.rgb * bb.w, bb.w);
}

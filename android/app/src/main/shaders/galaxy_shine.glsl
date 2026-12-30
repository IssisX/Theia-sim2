// The light of young stars in a particle of gas, in 16 bits: what was born lately as a share of its mass, by the logarithm.
// The lower eight: hot blue stars. The upper eight: only the youngest, which make the gas around them glow red.
uint packShine(vec2 s) {
    vec2 q = clamp((log2(max(s, vec2(1e-9))) + 20.0) * 12.75, 1.0, 255.0);
    return uint(q.x + 0.5) | uint(q.y + 0.5) << 8;
}
vec2 unpackShine(uint bits) { return exp2(vec2(bits & 255u, bits >> 8 & 255u) / 12.75 - 20.0); }

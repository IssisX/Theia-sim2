// Snapshot encoding: positions 3 x 21 bits with asinh companding (1.2e-5 R near the origin, twice that in scenes with
// stars or black holes: see POS_COMPAND_K), velocities and energies as half floats. 24 bytes per particle, stored in
// particle-id order.
vec2 octEncode(vec3 n) {
    float s = abs(n.x) + abs(n.y) + abs(n.z);
    if (s < 1e-9) return vec2(0.0);
    n /= s;
    vec2 e = n.xy;
    if (n.z < 0.0) e = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return e;
}
vec3 octDecode(vec2 e) {
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}
uvec2 encodePosition(vec3 p, float rhoScale) {
    vec3 a = abs(p) / POS_COMPAND_A;
    vec3 q = sign(p) * log(a + sqrt(a * a + 1.0)) / POS_COMPAND_K(rhoScale);
    uvec3 u = uvec3(clamp(q * 0.5 + 0.5, 0.0, 1.0) * 2097151.0 + 0.5);
    return uvec2(u.x | (u.y << 21), (u.y >> 11) | (u.z << 10));
}
vec3 decodePosition(uvec2 w, float rhoScale) {
    uvec3 u = uvec3(w.x & 0x1FFFFFu, (w.x >> 21) | ((w.y & 0x3FFu) << 11), (w.y >> 10) & 0x1FFFFFu);
    vec3 q = (vec3(u) / 2097151.0 * 2.0 - 1.0) * POS_COMPAND_K(rhoScale);
    return POS_COMPAND_A * sinh(q);
}

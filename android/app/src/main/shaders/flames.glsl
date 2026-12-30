// Gas that stands above the surface of a star: a seam of short tongues all around, and here and there curtains and flames of it that a magnetic
// field holds up. Needs space.glsl.
const float FLAMES_REACH = 0.34;  // radii

// The light of it at a place. `at`: from the middle of the star, in radii. `fur`: 1 = with the seam. `hot`: see hotness().
vec3 flameAt(vec3 at, float lod, float fur, float hot) {
    float far = length(at), high = far - 1.0;
    if (high <= 0.0 || high > FLAMES_REACH) return vec3(0.0);
    vec3 out_ = at / far;
    float turn = fr.space.y / (GRAIN_LIFE * float(GRAIN_TURNS));
    // The higher, the farther it has been carried aside.
    vec4 one = grain(out_ + vec3(0.9 * high, 0.0, turn), lod, 0.9), two = grain(out_.zxy + vec3(turn, 0.9 * high, 0.0), lod, 0.9);
    vec3 there = normalize(out_ + (vec3(one.b, two.b, one.b - two.b + 0.5) - 0.5) * (1.6 * high / (0.12 + high)) * 0.34);
    float wall = curtainAt(there, lod), tall = 0.03 + 0.26 * wall * smoothstep(0.35, 0.65, two.b), left = 1.0 - high / tall;
    // Threads that rise in it, finer ones on larger ones.
    vec3 thread = there * (1.0 + 0.22 * high) - vec3(0.0, 0.0, turn);
    vec4 a = grain(thread, lod, 2.1), b = grain(thread.yzx, lod, 5.3);
    float net = 0.5 * a.g + 0.3 * b.g + 0.5 * (a.b - 0.5) + 0.4 * (b.a - 0.5);
    float body = wall * smoothstep(0.0, 0.7, left + 0.9 * (net - 0.30)) * (0.12 + 1.5 * smoothstep(0.15, 0.75, net));
    vec3 light = mix(mix(vec3(0.95, 0.13, 0.04), vec3(0.24, 0.20, 1.05), hot), mix(vec3(1.30, 0.50, 0.13), vec3(0.62, 0.80, 1.45), hot), smoothstep(0.1, 0.9, body * (0.5 + left))) * (1.7 * body);
    if (fur > 0.0) {
        float hairs = 0.6 * grain(there * (1.0 + 0.15 * high), lod, 6.3).a + 0.4 * grain(there.yzx * (1.0 + 0.15 * high), lod, 13.7).a;
        light += fur * mix(vec3(1.35, 0.42, 0.12), vec3(0.40, 0.62, 1.40), hot) * exp(-high / (0.004 + 0.020 * smoothstep(0.42, 0.66, hairs)));
    }
    return light;
}
// The light of all of it along a ray. `off`: where that passes the middle of the star, in radii.
vec3 flamesAt(vec3 off, vec3 ray, float size, float hot) {
    float lod = log2(max(size, 1e-6));
    return flameAt(off, lod, 1.0, hot) + flameAt(off + ray * 0.16, lod, 0.0, hot) + flameAt(off - ray * 0.16, lod, 0.0, hot);
}

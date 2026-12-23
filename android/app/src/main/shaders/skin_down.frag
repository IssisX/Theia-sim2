#version 460
#include "skin.glsl"

void main() {
    float base = skinBase(), most = skinReach(max(base - fr.planet.w, 2.0 * fr.range.x));
    vec4 mid = textureLod(shapeTex, vUv, 0.0);
    float own = smoothstep(0.4, 0.9, mid.w), z0 = mid.w > 0.0 ? mid.x / mid.w : 0.0;
    if (own < 1.0) {
        Around a = Around(0.0, 0.0);
        for (int k = -LOOKS; k <= LOOKS; ++k) {
            float t = float(k) / (float(LOOKS) + 0.5);
            vec4 s = textureLod(shapeTex, vUv + vec2(0.0, t * most), 0.0);
            if (s.w > 0.0) look(a, tapWeight(t) * s.w, s.x / s.w);
        }
        if (a.weight <= 0.0) {
            outShape = outGlow = vec4(0.0);
            return;
        }
        z0 = mix(a.depth / a.weight, z0, own);
    }
    float reach = skinReach(z0 + base);
    Fit f = Fit(0.0, 0.0, 0.0, 0.0, 0.0);
    float all = 0.0, across = 0.0;
    vec3 glow = vec3(0.0);
    for (int k = -TAPS; k <= TAPS; ++k) {
        float t = float(k) / float(TAPS + 1), w = tapWeight(t);
        vec2 uv = vUv + vec2(0.0, -t * reach);  // up in the picture is toward smaller v
        vec4 s = textureLod(shapeTex, uv, 0.0);
        all += w;
        if (s.w <= 0.0) continue;
        float z = s.x / s.w;
        w *= depthWeight(z - z0);
        add(f, w * s.w, t, z);
        across += w * s.y;
        glow += w * textureLod(glowTex, uv, 0.0).rgb;
    }
    if (f.s0 <= 0.0) {
        outShape = outGlow = vec4(0.0);
        return;
    }
    vec2 plane = solve(f);
    float cover = f.s0 / all;
    outShape = vec4(plane.x, across / f.s0, plane.y, 1.0) * cover;
    outGlow = vec4(glow / all, cover);
}

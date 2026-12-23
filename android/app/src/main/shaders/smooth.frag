#version 460
// Smooths the stair steps along ball edges (FXAA: find the edge, walk to its ends, shift the sample
// toward the other side) and brings the picture to display resolution. Alpha carries brightness.
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant) uniform Push { vec2 texel; vec2 pad; } pc;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

float luma(vec2 uv) { return textureLod(src, uv, 0.0).a; }

void main() {
    vec4 center = textureLod(src, vUv, 0.0);
    float m = center.a;
    vec2 t = pc.texel;
    float n = luma(vUv + vec2(0, -t.y)), s = luma(vUv + vec2(0, t.y));
    float w = luma(vUv + vec2(-t.x, 0)), e = luma(vUv + vec2(t.x, 0));
    float lo = min(m, min(min(n, s), min(w, e))), hi = max(m, max(max(n, s), max(w, e)));
    float range = hi - lo;
    if (range < max(0.03, hi * 0.10)) {
        outColor = vec4(center.rgb, 1.0);
        return;
    }
    float nw = luma(vUv - t), se = luma(vUv + t);
    float ne = luma(vUv + vec2(t.x, -t.y)), sw = luma(vUv + vec2(-t.x, t.y));
    float across = abs(nw + sw - 2.0 * w) + 2.0 * abs(n + s - 2.0 * m) + abs(ne + se - 2.0 * e);
    float down = abs(nw + ne - 2.0 * n) + 2.0 * abs(w + e - 2.0 * m) + abs(sw + se - 2.0 * s);
    bool level = across >= down;  // the edge runs left to right

    float l1 = level ? n : w, l2 = level ? s : e;
    float g1 = abs(l1 - m), g2 = abs(l2 - m);
    vec2 side = level ? vec2(0, t.y) : vec2(t.x, 0);
    if (g1 >= g2) side = -side;
    float edgeLuma = 0.5 * (m + (g1 >= g2 ? l1 : l2)), enough = 0.25 * max(g1, g2);

    vec2 along = level ? vec2(t.x, 0) : vec2(0, t.y);
    vec2 start = vUv + 0.5 * side;
    const float STEP[7] = float[](1.0, 1.0, 1.5, 2.0, 2.0, 4.0, 8.0);
    float da = 0.0, db = 0.0, la = 0.0, lb = 0.0;
    bool doneA = false, doneB = false;
    for (int i = 0; i < 7 && !(doneA && doneB); ++i) {
        if (!doneA) { da += STEP[i]; la = luma(start - along * da) - edgeLuma; doneA = abs(la) >= enough; }
        if (!doneB) { db += STEP[i]; lb = luma(start + along * db) - edgeLuma; doneB = abs(lb) >= enough; }
    }
    float nearest = min(da, db);
    bool flips = ((da < db ? la : lb) < 0.0) != (m - edgeLuma < 0.0);
    float shift = flips ? 0.5 - nearest / (da + db) : 0.0;

    // Balls of a pixel or two have no edge to walk along; blend those with their neighborhood.
    float mean = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0;
    float speck = smoothstep(0.0, 1.0, clamp(abs(mean - m) / range, 0.0, 1.0));
    shift = max(shift, speck * speck * 0.6);
    outColor = vec4(textureLod(src, vUv + side * shift, 0.0).rgb, 1.0);
}

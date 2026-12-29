// A particle at the shown moment, between two recorded ones. Cubic Hermite interpolation uses the recorded velocities,
// so slow motion stays smooth between keyframes and works in either direction.
#include "quantize.glsl"
layout(std140, set = 1, binding = 0) uniform ConfigBlock { SimConfig cfg; };
layout(std430, set = 1, binding = 1) readonly buffer SnapA { uint snapA[]; };
layout(std430, set = 1, binding = 2) readonly buffer SnapB { uint snapB[]; };
layout(std430, set = 1, binding = 3) readonly buffer MaterialBlock { uint materialOf[]; };

struct Recorded {
    vec3 p;
    vec4 v;  // w: energy
    float rho, h;
    vec3 normal;
    float surface;
    uint mat, clump;
    bool gone;  // a black hole has swallowed it
};

Recorded recorded(uint i) {
    uint o = i * SNAPSHOT_WORDS, last = snapB[o + 5u];
    float t = fr.replay.x, dt = fr.replay.y;
    vec3 pa = decodePosition(uvec2(snapA[o], snapA[o + 1u]), cfg.rhoScale);
    vec3 pb = decodePosition(uvec2(snapB[o], snapB[o + 1u]), cfg.rhoScale);
    vec4 va = vec4(unpackHalf2x16(snapA[o + 2u]), unpackHalf2x16(snapA[o + 3u]));
    vec4 vb = vec4(unpackHalf2x16(snapB[o + 2u]), unpackHalf2x16(snapB[o + 3u]));
    float ra = lowerHalf(snapA[o + 4u]) / cfg.rhoScale, rb = lowerHalf(snapB[o + 4u]) / cfg.rhoScale;
    vec3 wayA = dt * va.xyz, wayB = dt * vb.xyz;

    Recorded q;
    q.gone = false;
    vec4 hole = vec4(0.0);
    if (cfg.rhoScale > 1.0 && (ra <= 0.0 || rb <= 0.0)) {  // see sim_snapshot.comp
        // The later moment does not know it any more. Until a hole has it, it falls toward that and stays what it was.
        q.gone = ra <= 0.0;
        if (q.gone) ra = 1.0;
        vb = va;
        rb = ra;
        last = snapA[o + 5u];
        float left = 1e30;
        for (uint k = 0u; k < MAX_HOLES; ++k) {
            float d = distance(pa, fr.gulp[k].xyz) - fr.gulp[k].w;
            if (fr.gulp[k].w <= 0.0 || d >= left) continue;
            left = d;
            hole = fr.gulp[k];
        }
        pb = pa + wayA;
        if (left < 1e30) {
            vec3 out_ = (pa - hole.xyz) / max(left + hole.w, 1e-9);
            float lasts = clamp(left / max(-dot(wayA, out_), 1e-9), 1e-3, 1.0);  // that long, as a share of the time between
            pb = hole.xyz + hole.w * out_;
            wayA *= lasts;
            wayB = 1.5 * (pb - pa);  // faster and faster
            t = min(t / lasts, 1.0);
        }
        if (t >= 1.0) q.gone = true;
    }
    float t2 = t * t, t3 = t2 * t;
    q.p = (2.0 * t3 - 3.0 * t2 + 1.0) * pa + (t3 - 2.0 * t2 + t) * wayA + (3.0 * t2 - 2.0 * t3) * pb + (t3 - t2) * wayB;
    if (distance(q.p, hole.xyz) < hole.w) q.gone = true;
    q.v = mix(va, vb, t);
    q.rho = mix(ra, rb, t);
    q.h = clamp(fr.replay.w * pow(fr.replay.z / q.rho, 1.0 / 3.0), cfg.hFloor, cfg.hMax);
    vec4 sa = unpackUnorm4x8(snapA[o + 5u]), sb = unpackUnorm4x8(last);
    q.normal = mix(octDecode(sa.xy * 2.0 - 1.0), octDecode(sb.xy * 2.0 - 1.0), t);
    q.surface = mix(sa.z, sb.z, t);
    q.mat = (materialOf[i >> 2] >> ((i & 3u) * 8u)) & 15u;
    q.clump = (t < 0.5 ? snapA[o + 5u] : last) >> 24;
    return q;
}

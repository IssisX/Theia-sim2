// Recorded snapshots -> renderer. Cubic Hermite interpolation uses the recorded velocities,
// so slow motion stays smooth between keyframes and works in either direction.
#include "publish_common.glsl"
#include "quantize.glsl"
layout(local_size_x = 64) in;
layout(std140, set = 1, binding = 0) uniform ConfigBlock { SimConfig cfg; };
layout(std430, set = 1, binding = 1) readonly buffer SnapA { uint snapA[]; };
layout(std430, set = 1, binding = 2) readonly buffer SnapB { uint snapB[]; };
layout(std430, set = 1, binding = 3) readonly buffer MaterialBlock { uint materialOf[]; };
#ifdef MEASURED_ROCK
layout(std430, set = 1, binding = 4) readonly buffer RockBlock { float cold[2 * COLD_SAMPLES]; uvec2 rock[]; };
#include "rock.h"
#else
layout(std430, set = 1, binding = 4) readonly buffer ColdBlock { float cold[]; };

float coldEnergy(uint m, float rho) {
    float x = (rho / cfg.mat[m].rho0 - 1.0) / (COLD_MAX - 1.0) * float(COLD_SAMPLES - 1);
    if (x <= 0.0) return 0.0;
    int i = min(int(x), COLD_SAMPLES - 2);
    int o = int(m) * COLD_SAMPLES + i;
    return mix(cold[o], cold[o + 1], x - float(i));
}
#endif

// `since`: from the recorded moment to the shown one.
vec3 frontOf(uint word, int noted, float since) {
    uint f = word >> 16, how = (fr.mode.y >> noted) & 3u;
    if (how == FRONTS_NONE) return vec3(FRONT_LAG + abs(since), 0.06 * unpackHalf2x16(word).y, 0.0);
    if (f == 0u) return vec3(-1.0, 0.0, 0.0);
    if (how == FRONTS_SHORT) return vec3(float(f & 255u) / 512.0 + since, exp2(float(f >> 8) / 12.5 - 20.0), 1.0);
    return vec3(frontAge(f) + since, frontEnergy(f), 1.0);
}

void main() {
    uint i = gl_GlobalInvocationID.x;
    if (i >= fr.mode.z) return;
    uint o = i * SNAPSHOT_WORDS;
    float t = fr.replay.x, dt = fr.replay.y;
    vec3 pa = decodePosition(uvec2(snapA[o], snapA[o + 1u]), cfg.rhoScale);
    vec3 pb = decodePosition(uvec2(snapB[o], snapB[o + 1u]), cfg.rhoScale);
    vec4 va = vec4(unpackHalf2x16(snapA[o + 2u]), unpackHalf2x16(snapA[o + 3u]));
    vec4 vb = vec4(unpackHalf2x16(snapB[o + 2u]), unpackHalf2x16(snapB[o + 3u]));
    float ra = lowerHalf(snapA[o + 4u]), rb = lowerHalf(snapB[o + 4u]);
    vec4 sa = unpackUnorm4x8(snapA[o + 5u]), sb = unpackUnorm4x8(snapB[o + 5u]);

    float t2 = t * t, t3 = t2 * t;
    vec3 p = (2.0 * t3 - 3.0 * t2 + 1.0) * pa + (t3 - 2.0 * t2 + t) * dt * va.xyz +
             (3.0 * t2 - 2.0 * t3) * pb + (t3 - t2) * dt * vb.xyz;
    vec4 v = mix(va, vb, t);
    float rho = mix(ra, rb, t);
    uint mat = (materialOf[i >> 2] >> ((i & 3u) * 8u)) & 3u;
    uint base = mat & 1u;
#ifdef MEASURED_ROCK
    RockRow row = rockRow(base, rho);
    RockState s = rockState(base, row, rho, v.w);
    float tempK = s.tempK;
    uint phase = rockPhase(row, s, v.w);
#else
    Material m = cfg.mat[base];
    float uth = v.w - coldEnergy(base, rho);
    float tempK = temperatureK(m, rho, uth);
    float pressure = evalTillotson(m, rho, v.w).pressure;
    uint phase = phaseOf(m, rho, uth, tempK, pressure);
#endif
    float h = clamp(fr.replay.w * pow(fr.replay.z / rho, 1.0 / 3.0), cfg.hFloor, cfg.hMax);
    vec3 n = mix(octDecode(sa.xy * 2.0 - 1.0), octDecode(sb.xy * 2.0 - 1.0), t);
    uint clump = (t < 0.5 ? snapA[o + 5u] : snapB[o + 5u]) >> 24;
    // The later moment knows the front that comes through in between, the earlier one what went before it.
    vec3 front = frontOf(snapB[o + 4u], SHOWN_FRONTS_B, (t - 1.0) * dt);
    if (front.x < frontLag(front, p, rho, mix(sa.z, sb.z, t)) - FRONT_RISE) front = frontOf(snapA[o + 4u], SHOWN_FRONTS_A, t * dt);
    publish(i, p, h, v.xyz, rho, tempK, front, mat, phase, clump, n, mix(sa.z, sb.z, t), 1.0);
}

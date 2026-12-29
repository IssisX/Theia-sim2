// Recorded snapshots -> renderer.
#include "publish_common.glsl"
#include "recorded.glsl"
layout(local_size_x = 64) in;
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
    Recorded q = recorded(i);
    if (q.gone) {
        publishGone(i, cfg.hFloor, q.mat);
        return;
    }
    uint base = q.mat & 1u;
#ifdef MEASURED_ROCK
    RockRow row = rockRow(base, q.rho);
    RockState s = rockState(base, row, q.rho, q.v.w);
    float tempK = s.tempK;
    uint phase = rockPhase(row, s, q.v.w);
#else
    Material m = cfg.mat[base];
    float uth = q.v.w - coldEnergy(base, q.rho);
    float tempK = temperatureK(m, q.rho, uth);
    float pressure = evalTillotson(m, q.rho, q.v.w).pressure;
    uint phase = phaseOf(m, q.rho, uth, tempK, pressure);
#endif
    // The later moment knows the front that comes through in between, the earlier one what went before it.
    float t = fr.replay.x, dt = fr.replay.y;
    uint o = i * SNAPSHOT_WORDS + 4u;
    vec3 front = frontOf(snapB[o], SHOWN_FRONTS_B, (t - 1.0) * dt);
    if (front.x < frontLag(front, q.p, q.rho, q.surface) - FRONT_RISE) front = frontOf(snapA[o], SHOWN_FRONTS_A, t * dt);
    publish(i, q.p, q.h, q.v.xyz, q.rho, tempK, front, q.mat, phase, q.clump, q.normal, q.surface, 1.0);
}

// SPH density with a self-consistent smoothing length, then the EOS, packed for the neighbors to read.
#define POS_ACCESS readonly
#define MATE_ACCESS writeonly
#include "sim_common.glsl"
#include "sim_mates.glsl"
#include "holes.glsl"
#ifdef STAR_GAS
#include "gas.h"
#endif
layout(local_size_x = 64) in;

const int MAX_ITER = 4;
// Relative error of h that is worth another round of sums. Smaller ones go into the prediction for the
// next step: one particle in fifty would ask for that round and make all that run beside it wait.
const float LAX = 1e-2, STRICT = 2e-3;

vec3 xi;
float invH;
float rho, dRhoDh;  // sums for unit particle mass

// Four neighbors at once: their loads overlap, and the kernel vanishes by itself out of reach.
void gather(uvec4 j) {
    vec3 d0 = xi - pos[j.x].xyz, d1 = xi - pos[j.y].xyz, d2 = xi - pos[j.z].xyz, d3 = xi - pos[j.w].xyz;
    vec4 q = sqrt(vec4(dot(d0, d0), dot(d1, d1), dot(d2, d2), dot(d3, d3))) * invH;
    vec4 w = max(1.0 - 0.5 * q, 0.0);
    vec4 w3 = w * w * w;
    vec4 kernel = w3 * w * (2.0 * q + 1.0);
    vec4 grad = -5.0 * w3;  // (dW/dq) / q
    rho += dot(kernel, vec4(1.0));
    dRhoDh -= dot(3.0 * kernel + q * q * grad, vec4(1.0));
}

void main() {
    uint i;
    bool walk;
    if (!takeParticle(i, walk)) return;
    xi = pos[i].xyz;
    float mi = pos[i].w;
    float h = pred[i].w;
    uvec2 head = listHead[i];
    uint rows = (head.x + 3u) >> 2;
    float hMost = pc.a == 1u ? cfg.hMax : min(cfg.hMax, uintBitsToFloat(head.y));
    h = min(h, hMost);

    float omega = 1.0, late = 0.0;  // late: the correction of h left to the next step
    float enough = st.dt > 0.0 ? LAX : STRICT;
    vec3 look = walk ? placeInTree(i, pc.b == 1u) : xi;
    for (int iter = 0; iter < MAX_ITER; ++iter) {
        invH = 1.0 / h;
        rho = dRhoDh = 0.0;
        if (walk) {
            float support = 2.0 * cfg.listReach * h;  // the tree may be a few steps old
            int lvl = int(cfg.levels) - 1;
            uint idx = 0u;
            while (true) {
                uint k = cfg.level[lvl].x + idx;
                vec3 d = max(max(boxMin(k).xyz - look, look - boxMax(k).xyz), vec3(0.0));
                if (dot(d, d) < support * support) {
                    if (lvl > 0) {
                        --lvl;
                        idx *= TREE_ARITY;
                        continue;
                    }
                    gather(leafRow(idx, 0u));
                    gather(leafRow(idx, 1u));
                }
                if (!treeNextNear(lvl, idx)) break;
            }
        } else {
            for (uint r = 0u; r < rows; ++r) gather(list[listRow(i, r)]);
        }
        float norm = mi * WENDLAND * invH * invH * invH;
        rho = max(rho, 1.0) * norm;  // never less than the particle itself
        dRhoDh *= norm * invH;
        float target = mi * pow(cfg.eta * invH, 3.0);
        omega = clamp(1.0 + h * dRhoDh / (3.0 * rho), 0.2, 4.0);
        float next = h * clamp(1.0 + (target - rho) / (3.0 * target * omega), 0.7, 1.4);
        next = clamp(next, cfg.hFloor, hMost);
        late = (next - h) / h;
        if (abs(late) < enough || iter == MAX_ITER - 1) break;
        h = next;
    }
    if (h >= 0.999 * hMost) omega = 1.0;

    uint mat = meta[i].y & 1u;
#if defined(GALAXIES)
    float u = galaxyEnergy(rho), tempK = 1e4;
    EosResult e = EosResult(galaxyPressure(rho), galaxySoundSpeed(rho));
    uint phase = PHASE_VAPOR;
    mat = 0u;
#elif defined(STAR_GAS)
    float u = max(aux[i].x, gasEnergy(rho, GAS_COLDEST));
    GasState e = gasState(rho, u);
    float tempK = 1e6 * e.temperature;
    uint phase = PHASE_VAPOR;
#elif defined(MEASURED_ROCK)
    RockRow row = rockRow(mat, rho);
    float u = max(aux[i].x, row.least);
    RockState e = rockState(mat, row, rho, u);
    float tempK = e.tempK;
    uint phase = rockPhase(row, e, u);
#else
    Material m = cfg.mat[mat];
    float uCold = coldEnergy(mat, rho);
    float u = max(aux[i].x, uCold + m.cv * cfg.minK);
    EosResult e = evalTillotson(m, rho, u);
    float uTh = u - uCold;
    float tempK = temperatureK(m, rho, uTh);
    // Sound is faster in rock that also resists a change of shape by its shear modulus, pc.v0.x, see sim_hydro.glsl.
    if (pc.v0.x > 0.0 && mat == 0u && tempK < meltingK(m, e.pressure))
        e.soundSpeed = sqrt(e.soundSpeed * e.soundSpeed + 4.0 / 3.0 * pc.v0.x / max(rho, m.rho0));
    uint phase = phaseOf(m, rho, uTh, tempK, e.pressure);
#endif
    float push = e.pressure / (omega * rho * rho);

    pred[i].w = h;
    thermo[i].xyz = vec3(rho, push, mat == 1u ? -e.soundSpeed : e.soundSpeed);
    mate[i] = packMate(pred[i].xyz, 1.0 / h, push, rho, e.soundSpeed, thermo[i].w, mat == 1u);
    aux[i].xyz = vec3(u, tempK, st.dt > 0.0 ? 3.0 * late / st.dt : 0.0);  // the force pass adds what the flow does to h
    meta[i].y = (meta[i].y & 0xFFFF00FFu) | (phase << 8);
}

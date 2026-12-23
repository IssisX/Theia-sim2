// Bindings and helpers shared by every solver pass. One descriptor set serves them all.
#extension GL_GOOGLE_include_directive : require
#include "gpu_types.h"

layout(std140, set = 0, binding = 0) uniform ConfigBlock { SimConfig cfg; };
layout(std430, set = 0, binding = 1) buffer StateBlock { SimState st; };
layout(std430, set = 0, binding = 2) buffer PosBlock { vec4 pos[]; };          // xyz, mass
layout(std430, set = 0, binding = 3) buffer VelBlock { vec4 vel[]; };          // velocity, internal energy
layout(std430, set = 0, binding = 4) buffer AccBlock { vec4 acc[]; };          // acceleration, du/dt
layout(std430, set = 0, binding = 5) buffer PredBlock { vec4 pred[]; };        // predicted velocity, smoothing length
layout(std430, set = 0, binding = 6) buffer ThermoBlock { vec4 thermo[]; };    // density, P/(Omega rho^2), sound speed, shear switch
layout(std430, set = 0, binding = 7) buffer AuxBlock { vec4 aux[]; };          // predicted u, temperature, div v, shock heating
layout(std430, set = 0, binding = 8) buffer GravBlock { vec4 grav[]; };        // gravity, potential
layout(std430, set = 0, binding = 9) buffer SurfBlock { vec4 surf[]; };        // outward normal * surface weight, exposure then energy radiated this step
layout(std430, set = 0, binding = 10) buffer MetaBlock { uvec2 meta[]; };      // particle id, material | phase << 8
layout(std430, set = 0, binding = 11) buffer PrevBlock { vec4 posPrev[]; };
layout(std430, set = 0, binding = 12) buffer NodeABlock { vec4 nodeA[]; };     // center of mass, squared opening radius
layout(std430, set = 0, binding = 13) buffer NodeBBlock { vec4 nodeB[]; };     // mass, Qxx, Qxy, Qxz
layout(std430, set = 0, binding = 14) buffer NodeCBlock { vec4 nodeC[]; };     // Qyy, Qyz, Qzz, bounding radius
layout(std430, set = 0, binding = 15) buffer BoxMinBlock { vec4 boxMin[]; };   // xyz, largest smoothing length
layout(std430, set = 0, binding = 16) buffer BoxMaxBlock { vec4 boxMax[]; };
layout(std430, set = 0, binding = 17) readonly buffer ColdBlock { float cold[]; };
layout(std430, set = 0, binding = 18) buffer ScratchBlock { vec4 scratch[]; };
layout(std430, set = 0, binding = 19) readonly buffer OrderBlock { uint order[]; };
layout(std430, set = 0, binding = 20) buffer KeyBlock { uint keys[]; };
layout(std430, set = 0, binding = 21) buffer SnapBlock { uint snapData[]; };
layout(std430, set = 0, binding = 22) buffer SnapHeaderBlock { SimState snapHeader[]; };

layout(push_constant) uniform Push {
    uint first;   // first particle, node level or pass index
    uint count;
    uint a;
    uint b;
    vec4 v0;
    vec4 v1;
} pc;

const float PI = 3.14159265358979;
const float WENDLAND = 21.0 / (16.0 * PI);  // C2 kernel, compact support 2h

float coldEnergy(uint m, float rho) {
    float x = (rho / cfg.mat[m].rho0 - 1.0) / (COLD_MAX - 1.0) * float(COLD_SAMPLES - 1);
    if (x <= 0.0) return 0.0;
    int i = min(int(x), COLD_SAMPLES - 2);
    int o = int(m) * COLD_SAMPLES + i;
    return mix(cold[o], cold[o + 1], x - float(i));
}

// Stackless depth-first walk over the implicit tree: step past the current subtree.
// Returns false when the walk is complete.
bool treeNext(inout int lvl, inout uint idx) {
    ++idx;
    if (idx >= cfg.level[lvl].y) return false;
    int up = min(findLSB(idx) / 3, int(cfg.levels) - 1 - lvl);
    idx >>= uint(3 * up);
    lvl += up;
    return true;
}

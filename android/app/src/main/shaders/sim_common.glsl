// Bindings and helpers shared by every solver pass. One descriptor set serves them all.
#extension GL_GOOGLE_include_directive : require
#include "gpu_types.h"
#ifdef GALAXIES
// They have three sorts of particles, one behind the other in the order of the tree: gas, up to cfg.listed, then stars, up to
// cfg.starsEnd, then dark matter. Those of a sort weigh the same, and no leaf has more than one of them.
#include "galaxy.h"
#endif

// A pass that only reads one of these defines it as `readonly` before including this file. Phone
// GPUs then fetch it through their texture cache, which matters in the neighbor loops.
#ifndef POS_ACCESS
#define POS_ACCESS
#endif
#ifndef PRED_ACCESS
#define PRED_ACCESS
#endif
#ifndef THERMO_ACCESS
#define THERMO_ACCESS
#endif
#ifndef TREE_ACCESS
#define TREE_ACCESS readonly
#endif
#ifndef LIST_ACCESS
#define LIST_ACCESS readonly
#endif
#ifndef GROUP_ACCESS
#define GROUP_ACCESS readonly
#endif
#ifndef LEAF_ACCESS
#define LEAF_ACCESS readonly
#endif
#ifndef SCRATCH_ACCESS
#define SCRATCH_ACCESS
#endif
#ifndef MATE_ACCESS
#define MATE_ACCESS readonly
#endif

layout(std140, set = 0, binding = 0) uniform ConfigBlock { SimConfig cfg; };
layout(std430, set = 0, binding = 1) restrict buffer StateBlock { SimState st; };
layout(std430, set = 0, binding = 2) restrict POS_ACCESS buffer PosBlock { vec4 pos[]; };  // xyz, mass
layout(std430, set = 0, binding = 3) restrict buffer VelBlock { vec4 vel[]; };        // velocity, internal energy
layout(std430, set = 0, binding = 4) restrict buffer AccBlock { vec4 acc[]; };        // pressure and viscosity force per mass, du/dt
layout(std430, set = 0, binding = 5) restrict PRED_ACCESS buffer PredBlock { vec4 pred[]; };   // predicted velocity, smoothing length
layout(std430, set = 0, binding = 6) restrict THERMO_ACCESS buffer ThermoBlock { vec4 thermo[]; };  // density, P/(Omega rho^2), sound speed (negative: iron), shear switch
layout(std430, set = 0, binding = 7) restrict buffer AuxBlock { vec4 aux[]; };        // predicted u, temperature, three times the growth rate of h, shock heating
layout(std430, set = 0, binding = 8) restrict buffer GravBlock { vec4 grav[]; };      // gravity, potential
layout(std430, set = 0, binding = 9) restrict buffer SurfBlock { vec4 surf[]; };      // outward normal * surface weight, exposure
layout(std430, set = 0, binding = 10) restrict buffer MetaBlock { uvec2 meta[]; };    // particle id, material | phase << 8 | last shock << 16, see front.glsl. In small worlds that is how broken it is
// What a black hole has swallowed has no mass any more, see sim_kickdrift.glsl.
layout(std430, set = 0, binding = 11) restrict buffer LedgerBlock { float ledger[]; };  // energy radiated in this cycle
layout(std430, set = 0, binding = 12) restrict TREE_ACCESS buffer NodeBlock { uvec4 node[]; };  // see nodeA, nodeB
layout(std430, set = 0, binding = 13) restrict TREE_ACCESS buffer BoxBlock { vec4 box[]; };    // see boxMin, boxMax
#ifdef MEASURED_ROCK
layout(std430, set = 0, binding = 14) restrict readonly buffer RockBlock { float cold[2 * COLD_SAMPLES]; uvec2 rock[]; };
#else
layout(std430, set = 0, binding = 14) restrict readonly buffer ColdBlock { float cold[]; };
#endif
#ifdef SCRATCH_BITS
layout(std430, set = 0, binding = 15) restrict SCRATCH_ACCESS buffer ScratchBlock { uvec4 scratch[]; };
#else
layout(std430, set = 0, binding = 15) restrict SCRATCH_ACCESS buffer ScratchBlock { vec4 scratch[]; };
#endif
layout(std430, set = 0, binding = 16) restrict readonly buffer OrderBlock { uint order[]; };
layout(std430, set = 0, binding = 17) restrict LIST_ACCESS buffer ListBlock { uvec4 list[]; };
layout(std430, set = 0, binding = 18) restrict LIST_ACCESS buffer ListHeadBlock { uvec2 listHead[]; };  // entries, longest h they serve; then see queueSlot
layout(std430, set = 0, binding = 19) restrict MATE_ACCESS buffer MateBlock { uvec4 mate[]; };  // what neighbors ask about, see sim_mates.glsl
layout(std430, set = 0, binding = 20) restrict GROUP_ACCESS buffer GroupBlock { uvec4 group[]; };  // see GROUP_ROWS
layout(std430, set = 0, binding = 21) restrict LEAF_ACCESS buffer LeafBlock { uvec4 leaves[]; };  // see LEAF_ROWS

// Bits that are no float must not travel as one: a GPU may drop or replace those that spell no ordinary number.
#define nodeA(k) uintBitsToFloat(node[2u * (k)])  // center of mass, squared opening radius
#define nodeB(k) node[2u * (k) + 1u]              // mass (a float), quadrupole moments: see packMoments
#define boxMin(k) box[2u * (k)]        // xyz, largest smoothing length
#define boxMax(k) box[2u * (k) + 1u]

layout(push_constant) uniform Push {
    uint first;   // first particle, node level or pass index
    uint count;
    uint a;
    uint b;
    vec4 v0;
    vec4 v1;
    vec4 v2;
    vec4 v3;
} pc;

uint bitsOf(bvec4 b) { return uint(b.x) | uint(b.y) << 1 | uint(b.z) << 2 | uint(b.w) << 3; }

// A node's bounding radius from its squared opening radius.
float nodeRadius(float open2) { return sqrt(open2) / cfg.invTheta; }

// Quadrupole moments stay below twice mass times radius squared. As shares of that, 16 bits each hold them.
float momentScale(float m, float open2) { return 2.0 * m * open2 / (cfg.invTheta * cfg.invTheta); }

uvec4 packMoments(float m, float open2, vec3 xx_xy_xz, vec3 yy_yz_zz) {
    float share = 1.0 / momentScale(m, open2);
    vec3 a = xx_xy_xz * share, b = yy_yz_zz * share;
    return uvec4(floatBitsToUint(m), packSnorm2x16(a.xy), packSnorm2x16(vec2(a.z, b.x)), packSnorm2x16(b.yz));
}

// Of galaxies: the last digit of a node's mass tells whether there is dark matter in it. `end`: the first particle behind it.
uint markDark(uint mass, uint end) { return cfg.starsEnd == 0u ? mass : mass & ~1u | uint(min(end, cfg.n) > cfg.starsEnd); }

#ifdef MAKES_TREE
// A node without anyone in it: far away, without mass, and its box is inside out, so nothing touches it.
void nobody(uint k) {
    node[2u * k] = floatBitsToUint(vec4(1e6, 1e6, 1e6, 0.0));
    nodeB(k) = uvec4(0u);
    boxMin(k) = vec4(vec3(1e15), 0.0);
    boxMax(k) = vec4(vec3(-1e15), 0.0);
}
#endif

const float PI = 3.14159265358979;
const float WENDLAND = 21.0 / (16.0 * PI);  // C2 kernel, compact support 2h

#ifdef MEASURED_ROCK
#include "rock.h"
#else
float coldEnergy(uint m, float rho) {
    float x = (rho / cfg.mat[m].rho0 - 1.0) / (COLD_MAX - 1.0) * float(COLD_SAMPLES - 1);
    if (x <= 0.0) return 0.0;
    int i = min(int(x), COLD_SAMPLES - 2);
    int o = int(m) * COLD_SAMPLES + i;
    return mix(cold[o], cold[o + 1], x - float(i));
}
#endif

// Where row `r` of particle i's neighbor list is. The rows of a workgroup's 64 particles sit side by side.
uint listRow(uint i, uint r) { return ((i >> 6) * LIST_ROWS + r) * 64u + (i & 63u); }

// Behind the list heads is a queue of those whose list ran over. It is filled from the front, and from the back by those
// whose leaf does not know which leaves are near by. Then come the walkers, who have to search the tree in every pass.
// How many are at both ends, and how many walkers there are, is behind them.
uint queueSlot(uint k) { return cfg.n + k; }
uint walkerSlot(uint k) { return 2u * cfg.n + k; }
uint queueCount() { return 2u * cfg.n + cfg.walkerRoom; }
uint walkerCount() { return queueCount() + 1u; }

// Who waits at a place of the queue. False: nobody. Places are workgroups of it with the bits of their number turned around,
// which spreads both ends evenly over them. So all portions of the pass take the same time, and frames keep theirs.
bool waits(uint place, out uint i) {
    uint k = bitfieldReverse(place >> 6) >> pc.b << 6 | (place & 63u);
    uvec2 count = listHead[queueCount()];
    if (k >= count.x && (k >= cfg.listed || k + count.y < cfg.listed)) return false;
    i = listHead[queueSlot(k)].x;
    return true;
}

// The particle an invocation works on in the passes that read neighbor lists, and whether it has to
// search the tree. pc.a = 1: all of them do, because there are no lists yet. False: nothing to do.
bool takeParticle(out uint i, out bool walks) {
    i = pc.first + gl_GlobalInvocationID.x;
    uint queue = (cfg.listed + 63u) & ~63u;  // the invocations past the last particle's workgroup
    walks = true;
    if (i >= queue) {
        uint k = i - queue;
        if (k >= listHead[walkerCount()].x) return false;
        i = listHead[walkerSlot(k)].x;
        return i < cfg.n && pos[i].w > 0.0;
    }
    if (i >= pc.first + pc.count || pos[i].w == 0.0) return false;
    if (pc.a == 1u) return true;
    uint entries = listHead[i].x;
    walks = entries > 4u * LIST_ROWS;
    return entries != LIST_QUEUED;
}

// Stackless depth-first walk over the implicit tree: step past the current subtree.
// Returns false when the walk is complete, after the last of so many nodes.
bool treeNext(inout int lvl, inout uint idx, uint nodes) {
    ++idx;
    if (idx >= nodes) return false;
    int up = min(findLSB(idx) / 3, int(cfg.levels) - 1 - lvl);
    idx >>= uint(3 * up);
    lvl += up;
    return true;
}
bool treeNext(inout int lvl, inout uint idx) { return treeNext(lvl, idx, cfg.level[lvl].y); }
bool treeNextNear(inout int lvl, inout uint idx) { return treeNext(lvl, idx, cfg.level[lvl].z); }  // only where there can be neighbors


// The eight particles of a leaf in two rows. Slots past the end point at the void particle n,
// which is out of everyone's reach.
uvec4 leafRow(uint leaf, uint r) {
    return min(uvec4(leaf * TREE_ARITY + 4u * r) + uvec4(0u, 1u, 2u, 3u), uvec4(cfg.n));
}

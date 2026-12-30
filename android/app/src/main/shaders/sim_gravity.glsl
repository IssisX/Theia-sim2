// Barnes-Hut self-gravity with quadrupole moments. A particle reads the pull of the far masses off its leaf's
// series and adds the few cells and leaves near by. Where a leaf's lists ran over it goes through its group's,
// and members of a group too spread out for a shared walk search the tree themselves.
// Runs in the last step of a cycle and completes that step's predicted velocities with the gravity
// kick they still lack, so pressure work and viscosity see the true motion and energy is conserved
// across the kick.
#define POS_ACCESS readonly
#define SCRATCH_ACCESS readonly
#define SCRATCH_BITS
#include "sim_common.glsl"
#include "sim_pack.glsl"
#include "sim_series.glsl"
layout(local_size_x = 64) in;

vec3 xi;
uint ownLeaf;
float coarse;                // leaves larger than this are too coarse in packed form: a close pair would feel it
vec4 total = vec4(0.0);      // pull, potential
#ifdef GALAXIES
float mass, eps2;            // of each particle in the leaf at hand, and how soft it is with this one
// The same for the leaf of `i`.
void whose(uint i) {
    bool dark = i >= cfg.starsEnd;
    mass = dark ? cfg.sortMass.z : i >= cfg.listed ? cfg.sortMass.y : cfg.sortMass.x;
    eps2 = max(ownEps2, dark ? cfg.darkEps2 : cfg.eps2);
}
#define PAIR_EPS2 eps2
#else
vec4 particles = vec4(0.0);  // the same from single particles, for mass one
#define PAIR_EPS2 cfg.eps2
#endif

void pullCells(uvec4 k) {
    Cells c = loadCells(k);
    vec4 dx = xi.x - c.x, dy = xi.y - c.y, dz = xi.z - c.z;
    vec4 ir2 = 1.0 / (dx * dx + dy * dy + dz * dz + EPS2(c));
    vec4 ir = sqrt(ir2);
    vec4 ir3 = ir * ir2;
    vec4 ir5 = ir3 * ir2;
    vec4 qx = c.xx * dx + c.xy * dy + c.xz * dz;
    vec4 qy = c.xy * dx + c.yy * dy + c.yz * dz;
    vec4 qz = c.xz * dx + c.yz * dy + c.zz * dz;
    vec4 dqd = dx * qx + dy * qy + dz * qz;
    vec4 p = c.m * ir3 + 2.5 * dqd * ir5 * ir2;
    total += vec4(sum(qx * ir5 - dx * p), sum(qy * ir5 - dy * p), sum(qz * ir5 - dz * p), -sum(c.m * ir + 0.5 * dqd * ir5));
}

void pullFour(vec4 dx, vec4 dy, vec4 dz) {
    vec4 ir = inversesqrt(dx * dx + dy * dy + dz * dz + PAIR_EPS2);
    vec4 s = ir * ir * ir;
#ifdef GALAXIES
    total -= mass * vec4(dot(dx, s), dot(dy, s), dot(dz, s), sum(ir));
#else
    particles -= vec4(dot(dx, s), dot(dy, s), dot(dz, s), sum(ir));
#endif
}

void pullExactly(uint leaf) {
    for (uint r = 0u; r < 2u; ++r) {
        uvec4 k = leafRow(leaf, r);
        vec3 d0 = xi - pos[k.x].xyz, d1 = xi - pos[k.y].xyz, d2 = xi - pos[k.z].xyz, d3 = xi - pos[k.w].xyz;
        pullFour(vec4(d0.x, d1.x, d2.x, d3.x), vec4(d0.y, d1.y, d2.y, d3.y), vec4(d0.z, d1.z, d2.z, d3.z));
    }
}

void pullLeaf(uint leaf) {
    if (leaf >= cfg.level[0].y || leaf == ownLeaf) return;  // the rest of a list's last row, or done already
#ifdef GALAXIES
    whose(leaf << LEAF_SHIFT);
#endif
    uvec4 head = scratch[PACK_ROWS * leaf];
    vec3 from = xi - uintBitsToFloat(head.xyz), size = packedSize(head.w).xyz;
    // The last leaf may have fewer than eight, which its packed form does not tell.
    if (max(size.x, max(size.y, size.z)) > coarse || leaf == (st.living - 1u) >> LEAF_SHIFT) {
        pullExactly(leaf);
        return;
    }
    for (uint r = 1u; r < 3u; ++r) {
        vec4 dx, dy, dz;
        packedOffsets(scratch[PACK_ROWS * leaf + r], from, size, dx, dy, dz);
        pullFour(dx, dy, dz);
    }
}

void main() {
    if (gl_GlobalInvocationID.x >= pc.count) return;
    uint i = pc.first + gl_GlobalInvocationID.x;
    if (i >= st.living) {
        grav[i] = vec4(0.0);
        return;
    }
    xi = pos[i].xyz;
    ownLeaf = i >> LEAF_SHIFT;
    coarse = 0.05 * PACK_STEPS * sqrt(cfg.eps2);
#ifdef GALAXIES
    ownEps2 = i >= cfg.starsEnd ? cfg.darkEps2 : cfg.eps2;
    whose(i);
#endif
    pullExactly(ownLeaf);
    uint block = ownLeaf * LEAF_ROWS;
    uvec4 head = leaves[block];
    Series far;
    if (head.y != LISTS_NONE) {
        for (uint r = 0u; r < SERIES_ROWS; ++r) far.row[r] = uintBitsToFloat(leaves[block + 1u + r]);
        total += seriesAt(far, xi - nodeA(ownLeaf).xyz);
        block += LEAF_POOL;
        for (uint r = head.w; r < head.w + head.y; ++r) {
            uvec4 k = leaves[block + r];
            pullCells(min(k & 0xFFFFu, uvec4(cfg.nodeCount)));
            pullCells(min(k >> 16, uvec4(cfg.nodeCount)));
        }
        for (uint r = LEAF_POOL_ROWS - head.z; r < LEAF_POOL_ROWS; ++r) {
            uvec4 k = leaves[block + r];
            for (int s = 0; s < 4; ++s) {
                pullLeaf(k[s] & 0xFFFFu);
                pullLeaf(k[s] >> 16);
            }
        }
    } else if (group[(i >> GROUP_SHIFT) * GROUP_ROWS].x != LISTS_NONE) {
        block = (i >> GROUP_SHIFT) * GROUP_ROWS;
        head = group[block];
        for (uint r = 0u; r < SERIES_ROWS; ++r) far.row[r] = uintBitsToFloat(group[block + 1u + r]);
        total += seriesAt(far, xi - nodeA(cfg.level[GROUP_LEVEL].x + (i >> GROUP_SHIFT)).xyz);
        block += GROUP_POOL;
        for (uint r = 0u; r < head.x; ++r) pullCells(group[block + r]);
        for (uint r = GROUP_POOL_ROWS - head.y; r < GROUP_POOL_ROWS; ++r) {
            uvec4 k = group[block + r];
            for (int s = 0; s < 4; ++s) pullLeaf(k[s]);
        }
    } else {
        int lvl = int(cfg.levels) - 1;
        uint idx = 0u;
        while (true) {
            uint k = cfg.level[lvl].x + idx;
            vec4 na = nodeA(k);
            vec3 d = xi - na.xyz;
            if (dot(d, d) > na.w) {
                pullCells(uvec4(k, uvec3(cfg.nodeCount)));
            } else if (lvl > 0) {
                --lvl;
                idx *= TREE_ARITY;
                continue;
            } else {
                pullLeaf(idx);
            }
            if (!treeNext(lvl, idx)) break;
        }
    }
    float m = pos[i].w;
#ifdef GALAXIES
    total.w += m * inversesqrt(ownEps2);  // remove the softened self-interaction
#else
    total += m * particles;  // all particles weigh the same
    total.w += m * inversesqrt(cfg.eps2);
#endif
    if (st.velocityKeep < 1.0) {
        // A body that is going to turn settles as if it did, seen by someone who turns with it: pushed off the axis.
        vec4 spin = (meta[i].y & 2u) != 0u ? pc.v3 : pc.v2;
        total.xy += spin.w * spin.w * (xi.xy - spin.xy);
    }
    grav[i] = total;
    pred[i].xyz += (st.cycleTime + st.dt - st.openKick) * total.xyz;
}

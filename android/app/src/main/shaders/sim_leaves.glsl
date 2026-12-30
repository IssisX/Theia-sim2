// Each tree leaf, eight particles that lie next to each other, picks from its group's lists what concerns it.
// The far cells of its group's list join the series, which all eight then read off in one go. Left are the
// few cells and leaves whose pull changes across the leaf, and the leaves that may hold SPH neighbors.
// Many leaves run in lockstep on a phone, so the tests only set bits, 32 for eight rows of the group's lists, and
// a short loop then turns those into entries: see sim_lists.comp.
#define LEAF_ACCESS
#define SCRATCH_ACCESS readonly
#define SCRATCH_BITS
#include "sim_common.glsl"
#include "sim_pack.glsl"
#include "sim_series.glsl"
#include "sim_walk.glsl"
layout(local_size_x = 64) in;

struct Rows { uvec4 row; uint count; };  // 16-bit numbers on their way into rows of eight, the latest in w

const uint NOTHING = 0xFFFFu, MOST_NEAR = 4u * GROUP_NEAR_ROWS;
uint from, pool, front = 0u, back = LEAF_POOL_ROWS;
uvec4 lists;
bool full = false;

void store(uvec4 row, bool atBack) {
    full = full || front == back;
    if (!full) leaves[pool + (atBack ? --back : front++)] = row;
}

void keep(inout Rows r, uint k, bool atBack) {
    r.row = (r.count & 1u) == 0u ? uvec4(r.row.yzw, NOTHING << 16 | k) : uvec4(r.row.xyz, k << 16 | r.row.w & NOTHING);
    if ((++r.count & 7u) == 0u) store(r.row, atBack);
}

void finish(inout Rows r, bool atBack) {
    while ((r.count & 7u) != 0u) keep(r, NOTHING, atBack);
}

// Row r of the group's cells and, after them, of its leaves.
uint poolRow(uint r) { return from + GROUP_POOL + (r < lists.x ? r : GROUP_POOL_ROWS + r - lists.x - lists.y); }

void main() {
    if (gl_GlobalInvocationID.x >= pc.count) return;
    uint leaf = pc.first + gl_GlobalInvocationID.x;
    uint block = leaf * LEAF_ROWS;
    if (leaf << LEAF_SHIFT >= st.living) {
        leaves[block] = uvec4(0u);
        return;
    }
    from = (leaf >> (GROUP_SHIFT - LEAF_SHIFT)) * GROUP_ROWS;
    uvec4 head = uvec4(LISTS_NONE);
    lists = group[from];
    pool = block + LEAF_POOL;
    vec4 lo = boxMin(leaf);  // level 0 starts at node 0
    vec3 hi = boxMax(leaf).xyz;

    Rows near = Rows(uvec4(0u), 0u);
    bool known = lists.z != LISTS_NONE;
#ifdef GALAXIES
    ownEps2 = leaf << LEAF_SHIFT >= cfg.starsEnd ? cfg.darkEps2 : cfg.eps2;
#endif
    if (known) {
        uint bits = 0u;
        for (uint r = 0u; r < lists.z; ++r) {
            uvec4 k = group[from + GROUP_NEAR + r];
            for (int s = 0; s < 4; ++s) {
                uvec4 other = scratch[PACK_ROWS * min(k[s], cfg.level[0].y - 1u)];
                vec3 corner = uintBitsToFloat(other.xyz);
                vec4 size = packedSize(other.w);
                vec3 gap = max(max(corner - hi, lo.xyz - corner - size.xyz), vec3(0.0));
                float reach = 2.0 * cfg.listReach * max(lo.w, size.w);
                bits |= uint(dot(gap, gap) < reach * reach && k[s] < cfg.level[0].y) << (4u * (r & 7u) + uint(s));
            }
            if ((r & 7u) != 7u && r + 1u < lists.z) continue;
            while (bits != 0u) {
                uint b = uint(findLSB(bits));
                bits &= bits - 1u;
                keep(near, group[from + GROUP_NEAR + (r & ~7u) + (b >> 2)][b & 3u], false);
            }
        }
    } else {  // its group lies too far apart for such a list, a leaf mostly does not
        Walk w = fromTheRoot();
        uint open;
        do {
            open = childrenNear(w, lo, hi);
            if (w.lvl == 0)
                for (uint bits = open; bits != 0u; bits &= bits - 1u) keep(near, firstChild(w) + uint(findLSB(bits)), false);
            known = near.count <= MOST_NEAR;
        } while (known && next(w, open));
    }
    if (known) {
        finish(near, false);
        head.x = front;  // the pool has room for all a group can list
    } else {
        front = 0u;
    }
    head.w = front;

    if (lists.x != LISTS_NONE) {
        vec3 center = nodeA(leaf).xyz, middle = 0.5 * (lo.xyz + hi), extent = 0.5 * (hi - lo.xyz);
        float radius = nodeRadius(nodeA(leaf).w);
        float heavy = heaviest(center, radius, placeBefore(leaf << LEAF_SHIFT));
        Series far;
        for (uint r = 0u; r < SERIES_ROWS; ++r) far.row[r] = uintBitsToFloat(group[from + 1u + r]);
        far = shifted(far, center - nodeA(cfg.level[GROUP_LEVEL].x + (leaf >> (GROUP_SHIFT - LEAF_SHIFT))).xyz);

        Rows cells = Rows(uvec4(0u), 0u), direct = cells;
        uint rows = lists.x + lists.y, whole = 0u, single = 0u;  // bits: pulls as one body, or particle by particle
        for (uint r = 0u; r < rows; ++r) {
            uvec4 k = group[poolRow(r)];
            bool isLeaf = r >= lists.x;  // too close to some of the group to pull as one body, but maybe not to this leaf
            if (isLeaf) k = mix(k, uvec4(cfg.nodeCount), greaterThanEqual(k, uvec4(cfg.level[0].y)));
            Cells c = loadCells(k);
            vec4 dx = c.x - center.x, dy = c.y - center.y, dz = c.z - center.z;
            vec4 both = radius + sqrt(c.open2) / cfg.invTheta;
            vec4 r2 = min(dx * dx + dy * dy + dz * dz, 1e10);  // the void is so far away that the next line would overflow
            vec4 fits = vec4(lessThan(both * both, LEAF_REACH * LEAF_REACH * r2)) * vec4(lessThan(c.m, heavy * r2 * r2 * sqrt(r2)));
            addCells(far, c, center, fits);
            dx = max(abs(c.x - middle.x) - extent.x, 0.0);
            dy = max(abs(c.y - middle.y) - extent.y, 0.0);
            dz = max(abs(c.z - middle.z) - extent.z, 0.0);
            uint left = bitsOf(equal(fits, vec4(0.0)));
            uint near = isLeaf ? bitsOf(lessThanEqual(dx * dx + dy * dy + dz * dz, c.open2 * cfg.groupOpen)) : 0u;
            whole |= (left & ~near) << (4u * (r & 7u));
            single |= (left & near) << (4u * (r & 7u));
            if ((r & 7u) != 7u && r + 1u < rows) continue;
            while ((whole | single) != 0u) {
                bool one = whole == 0u;
                uint bits = one ? single : whole;
                uint b = uint(findLSB(bits));
                bits &= bits - 1u;
                uint id = group[poolRow((r & ~7u) + (b >> 2))][b & 3u];
                if (one) {
                    single = bits;
                    keep(direct, id, true);
                } else {
                    whole = bits;
                    keep(cells, id, false);
                }
            }
        }
        finish(cells, false);
        finish(direct, true);
        head.y = full ? LISTS_NONE : front - head.w;
        head.z = LEAF_POOL_ROWS - back;
        for (uint r = 0u; r < SERIES_ROWS; ++r) leaves[block + 1u + r] = floatBitsToUint(far.row[r]);
    }
    leaves[block] = head;
}

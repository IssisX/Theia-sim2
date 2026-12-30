// One tree walk for each group of 64 particles that lie next to each other in Hilbert order. What is far from
// the whole group becomes one series. The rest goes into lists, from which each leaf then picks its own: cells
// far enough from every member to pull as one body, leaves whose particles pull one by one, and leaves that
// may hold SPH neighbors before the lists are built again.
// Many groups run in lockstep on a phone, see sim_lists.comp. So a walk looks at the eight children of a node
// at once, short loops turn the answers into entries, and the series comes last, when all its cells are known.
#define GROUP_ACCESS
#define LEAF_ACCESS
#include "sim_common.glsl"
#include "sim_series.glsl"
#include "sim_walk.glsl"
layout(local_size_x = 64) in;

// The most that four nodes of a level can weigh, whose numbers within it are `k`.
vec4 fullMass(uvec4 k, int lvl) {
    float many = float(TREE_ARITY << (3 * lvl));
#ifdef GALAXIES
    uvec4 last = ((k + 1u) * TREE_ARITY << (3 * lvl)) - 1u;  // what comes later in the order is heavier
    return many * mix(mix(vec4(cfg.sortMass.x), vec4(cfg.sortMass.y), greaterThanEqual(last, uvec4(cfg.listed))), vec4(cfg.sortMass.z),
                      greaterThanEqual(last, uvec4(cfg.starsEnd)));
#else
    return vec4(cfg.particleMass * many);
#endif
}

void main() {
    if (gl_GlobalInvocationID.x >= pc.count) return;
    uint g = pc.first + gl_GlobalInvocationID.x;
    if (g << GROUP_SHIFT >= st.living) {
        group[g * GROUP_ROWS] = uvec4(0u);
        return;
    }
    uint self = cfg.level[GROUP_LEVEL].x + g;
    vec4 lo = boxMin(self);
    vec3 hi = boxMax(self).xyz;
    vec3 middle = 0.5 * (lo.xyz + hi), extent = 0.5 * (hi - lo.xyz);
    vec3 center = nodeA(self).xyz;
    float radius = nodeRadius(nodeA(self).w);
    float heavy = heaviest(center, radius, placeBefore(g << GROUP_SHIFT));
#ifdef GALAXIES
    ownEps2 = g << GROUP_SHIFT >= cfg.starsEnd ? cfg.darkEps2 : cfg.eps2;
#endif
    uint block = g * GROUP_ROWS, pool = block + GROUP_POOL;
    uint later = (g << (GROUP_SHIFT - LEAF_SHIFT)) * LEAF_ROWS;  // where its leaves' lists will be, until then room for the series' cells
    uvec4 head = uvec4(0u);

    uint cells = 0u, leafs = 0u, fars = 0u, open;
    bool full = false;
    Walk w = fromTheRoot();
    do {
        uint first = firstChild(w), smooth4 = 0u;
        open = 0u;
        for (uint s = 0u; s < TREE_ARITY; s += 4u) {
            uvec4 k = min(first + s + uvec4(0u, 1u, 2u, 3u), uvec4(cfg.nodeCount));
            mat4 a = transpose(mat4(nodeA(k.x), nodeA(k.y), nodeA(k.z), nodeA(k.w)));
            vec4 dx = max(abs(a[0] - middle.x) - extent.x, 0.0), dy = max(abs(a[1] - middle.y) - extent.y, 0.0);
            vec4 dz = max(abs(a[2] - middle.z) - extent.z, 0.0);
            open |= bitsOf(lessThanEqual(dx * dx + dy * dy + dz * dz, a[3] * cfg.groupOpen)) << s;
            dx = a[0] - center.x;
            dy = a[1] - center.y;
            dz = a[2] - center.z;
            vec4 r2 = dx * dx + dy * dy + dz * dz, both = radius + sqrt(a[3]) / cfg.invTheta;
            smooth4 |= (bitsOf(lessThan(both * both, GROUP_REACH * GROUP_REACH * r2)) &
                       bitsOf(lessThan(fullMass(TREE_ARITY * w.parent + s + uvec4(0u, 1u, 2u, 3u), w.lvl), heavy * r2 * r2 * sqrt(r2)))) << s;
        }
        uint there = children(w), apart = there & ~open;
        open &= there;
        for (uint bits = apart & smooth4; bits != 0u; bits &= bits - 1u, ++fars)
            leaves[later + (fars >> 2)][fars & 3u] = first + uint(findLSB(bits));
        for (uint bits = apart & ~smooth4; bits != 0u; bits &= bits - 1u, ++cells)
            group[pool + (cells >> 2)][cells & 3u] = first + uint(findLSB(bits));
        if (w.lvl == 0)
            for (uint bits = open; bits != 0u; bits &= bits - 1u) {
                ++leafs;
                group[pool + GROUP_POOL_ROWS - 1u - ((leafs - 1u) >> 2)][(leafs - 1u) & 3u] = first + uint(findLSB(bits));
            }
        // Room for another eight and for filling up two rows: else it is too spread out for one walk.
        full = cells + leafs + 14u > 4u * GROUP_POOL_ROWS || fars + 8u > 4u * TREE_ARITY * LEAF_ROWS;
    } while (!full && next(w, open));
    if (full) {
        head.x = LISTS_NONE;
    } else {
        for (; (cells & 3u) != 0u; ++cells) group[pool + (cells >> 2)][cells & 3u] = cfg.nodeCount;  // the void cell
        for (; (leafs & 3u) != 0u; ++leafs) group[pool + GROUP_POOL_ROWS - 1u - (leafs >> 2)][leafs & 3u] = cfg.level[0].y;
        for (; (fars & 3u) != 0u; ++fars) leaves[later + (fars >> 2)][fars & 3u] = cfg.nodeCount;
        head.xy = uvec2(cells, leafs) >> 2;
        Series far = noSeries();
        for (uint r = 0u; r < fars >> 2; ++r) addCells(far, loadCells(leaves[later + r]), center, vec4(1.0));
        for (uint r = 0u; r < SERIES_ROWS; ++r) group[block + 1u + r] = floatBitsToUint(far.row[r]);
    }

    if (g << GROUP_SHIFT >= cfg.listed) {  // neither has it neighbors
        head.z = 0u;
        group[block] = head;
        return;
    }
    uint nears = 0u;
    w = fromTheRoot();
    do {
        open = childrenNear(w, lo, hi);
        if (w.lvl == 0)
            for (uint bits = open; bits != 0u; bits &= bits - 1u, ++nears)
                group[block + GROUP_NEAR + (nears >> 2)][nears & 3u] = firstChild(w) + uint(findLSB(bits));
        full = nears + 8u > 4u * GROUP_NEAR_ROWS;
    } while (!full && next(w, open));
    if (!full) for (; (nears & 3u) != 0u; ++nears) group[block + GROUP_NEAR + (nears >> 2)][nears & 3u] = cfg.level[0].y;
    head.z = full ? LISTS_NONE : nears >> 2;
    group[block] = head;
}

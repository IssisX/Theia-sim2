// A walk through the tree that looks at the eight children of a node at once. Many walks run in lockstep on a phone, see
// sim_lists.comp, so there are no nested loops in it. What a child's test says goes into bits, and short loops turn those
// into entries.

// Where a walk is: the level of the children to look at, the node they belong to, and which nodes above them
// are still to be opened, eight bits for the siblings on each level, the lowest level's in the lowest bits.
struct Walk { int lvl; uint parent, open; };

Walk fromTheRoot() { return Walk(int(cfg.levels) - 2, 0u, 0u); }
uint firstChild(Walk w) { return cfg.level[w.lvl].x + TREE_ARITY * w.parent; }
uint children(Walk w) { return 255u >> (TREE_ARITY - min(cfg.level[w.lvl].y - TREE_ARITY * w.parent, TREE_ARITY)); }
uint childrenListed(Walk w) { return 255u >> (TREE_ARITY - min(cfg.level[w.lvl].z - TREE_ARITY * w.parent, TREE_ARITY)); }  // that hold particles with neighbors

// On to the next node, after its siblings' and children's bits in `open`. False: that was all.
bool next(inout Walk w, uint open) {
    if (w.lvl > 0) {
        w.open = w.open << 8 | open;
    } else {  // leaves have no children
        w.lvl = 1;
        w.parent >>= 3;
    }
    if (w.open == 0u) return false;
    int up = findLSB(w.open) >> 3;
    w.open >>= 8 * up;
    w.parent = w.parent >> (3 * up) << 3 | uint(findLSB(w.open));
    w.open &= w.open - 1u;
    w.lvl += up - 1;
    return true;
}

// Which children may hold neighbors of the particles in a box, whose lowest corner and largest smoothing length are `lo`.
uint childrenNear(Walk w, vec4 lo, vec3 hi) {
    uint first = firstChild(w), near = 0u;
    for (uint s = 0u; s < TREE_ARITY; s += 4u) {
        uvec4 k = min(first + s + uvec4(0u, 1u, 2u, 3u), uvec4(cfg.nodeCount - 1u));
        mat4 a = transpose(mat4(boxMin(k.x), boxMin(k.y), boxMin(k.z), boxMin(k.w)));
        mat4 b = transpose(mat4(boxMax(k.x), boxMax(k.y), boxMax(k.z), boxMax(k.w)));
        vec4 dx = max(max(a[0] - hi.x, lo.x - b[0]), 0.0), dy = max(max(a[1] - hi.y, lo.y - b[1]), 0.0);
        vec4 dz = max(max(a[2] - hi.z, lo.z - b[2]), 0.0), reach = 2.0 * cfg.listReach * max(a[3], lo.w);
        near |= bitsOf(lessThan(dx * dx + dy * dy + dz * dz, reach * reach)) << s;
    }
    return near & childrenListed(w);
}

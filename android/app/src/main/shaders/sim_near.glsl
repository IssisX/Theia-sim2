// A particle looks for its neighbors among the leaves that its own leaf found near by. Where a leaf has no such list,
// its particles search the tree. Phone GPUs run up to 128 particles in lockstep: a branch that one of them takes, all sit
// through, and a loop lasts as long as the longest. Hence plain stages instead of nested loops with branches: first
// which leaves are in reach, then which of their particles are.
#include "sim_pack.glsl"

const uint ROOM = 4u * LIST_ROWS;
// How much further a list reaches at least than the kernels it is made for, its own and those of others, for what moves until
// the next one is made. Until then none may grow by more than cfg.listReach / SPARE. So also a neighbor that has given up its
// margin for want of room knows whoever may reach it: the push between two is never felt by one of them alone.
const float SPARE = 1.05;

uint i;
vec3 xi;
float grow, ri;  // how far others reach, over their smoothing length, and how far i does

void visit(uint leaf);  // what is to be done with a leaf in reach
bool enough();          // and whether there is no need to look any further

// Which of four leaves have a box within reach, one bit in every other place. Numbers past the end have none.
uint leavesInReach(uvec4 leaf) {
    uvec4 k = PACK_ROWS * min(leaf, uvec4(cfg.level[0].y - 1u));
    uvec4 a = scratch[k.x], b = scratch[k.y], c = scratch[k.z], d = scratch[k.w];
    vec4 sa = packedSize(a.w), sb = packedSize(b.w), sc = packedSize(c.w), sd = packedSize(d.w);
    vec4 x = xi.x - uintBitsToFloat(uvec4(a.x, b.x, c.x, d.x)), y = xi.y - uintBitsToFloat(uvec4(a.y, b.y, c.y, d.y));
    vec4 z = xi.z - uintBitsToFloat(uvec4(a.z, b.z, c.z, d.z));
    x = max(max(-x, x - vec4(sa.x, sb.x, sc.x, sd.x)), 0.0);
    y = max(max(-y, y - vec4(sa.y, sb.y, sc.y, sd.y)), 0.0);
    z = max(max(-z, z - vec4(sa.z, sb.z, sc.z, sd.z)), 0.0);
    vec4 reach = max(vec4(ri), grow * vec4(sa.w, sb.w, sc.w, sd.w));
    uvec4 near = uvec4(lessThan(x * x + y * y + z * z, reach * reach)) & uvec4(lessThan(leaf, uvec4(cfg.level[0].y)));
    return near.x | near.y << 2 | near.z << 4 | near.w << 6;
}

bool inReach(uint k) {
    vec4 lo = boxMin(k);
    vec3 d = max(max(lo.xyz - xi, xi - boxMax(k).xyz), vec3(0.0));
    float reach = max(ri, grow * lo.w);
    return dot(d, d) < reach * reach;
}

const uint CHUNK = 16u;  // rows of eight leaves whose answers fit into 128 bits

uint count(uvec4 bits) {
    ivec4 c = bitCount(bits);
    return uint(c.x + c.y + c.z + c.w);
}

bool leafKnows() { return leaves[(i >> LEAF_SHIFT) * LEAF_ROWS].x != LISTS_NONE; }

void lookAround() {
    if (leafKnows()) {
        uint block = (i >> LEAF_SHIFT) * LEAF_ROWS, rows = leaves[block].x;
        block += LEAF_POOL;
        for (uint from = 0u; from < rows && !enough(); from += CHUNK) {
            uvec4 near = uvec4(0u);
            uint end = min(rows - from, CHUNK);
            for (uint r = 0u; r < end; ++r) {
                uvec4 two = leaves[block + from + r];
                near[r >> 2] |= (leavesInReach(two & 0xFFFFu) | leavesInReach(two >> 16) << 1) << (8u * (r & 3u));
            }
            uint at = from * 8u;
            for (uint left = count(near); left != 0u && !enough();) {
                if (near.x == 0u) {
                    near = uvec4(near.yzw, 0u);
                    at += 32u;
                    continue;
                }
                --left;
                uint k = at + uint(findLSB(near.x));
                near.x &= near.x - 1u;
                visit(bitfieldExtract(leaves[block + (k >> 3)][(k >> 1) & 3u], int(k & 1u) * 16, 16));
            }
        }
        return;
    }
    int lvl = int(cfg.levels) - 1;
    uint idx = 0u;
    while (true) {
        if (inReach(cfg.level[lvl].x + idx)) {
            if (lvl > 0) {
                --lvl;
                idx *= TREE_ARITY;
                continue;
            }
            visit(idx);
        }
        if (enough() || !treeNext(lvl, idx)) break;
    }
}

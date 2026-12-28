// A planet's surface is painted once, on the six sides of a box around it. Shared by the programs that do it, one after
// the other: world_bake, world_relief, world_coarsen, world_check. See Renderer::makeWorlds.
layout(push_constant) uniform Push {
    uint seed, theia, side;
    uint size;      // of a side at the level that is made or looked at
    uint from, to;  // where the level before it starts, and this one
    uint level;
} pc;

// The way from the center of a box to a dot on one of its six sides, in the order that a cube map wants them.
vec3 wayOf(ivec2 at, uint size) {
    vec2 p = (vec2(at) + 0.5) / float(size) * 2.0 - 1.0;
    vec3 way = pc.side == 0u ? vec3(1.0, -p.y, -p.x) : pc.side == 1u ? vec3(-1.0, -p.y, p.x) : pc.side == 2u ? vec3(p.x, 1.0, p.y) :
               pc.side == 3u ? vec3(p.x, -1.0, -p.y) : pc.side == 4u ? vec3(p.x, -p.y, 1.0) : vec3(-p.x, -p.y, -1.0);
    return normalize(way);
}

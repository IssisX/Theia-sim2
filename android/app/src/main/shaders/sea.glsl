// The sea of lava that is left of a planet: from the particles at the surface to a closed net, and rafts of crust that
// drift on it with single particles. Everything comes from the particles that are shown, on every frame. Needs particle.glsl.
#include "sides.glsl"
#include "drift.glsl"
#ifndef SEA_SET
#define SEA_SET 1
#endif
#ifndef SEA_ACCESS
#define SEA_ACCESS
#endif
layout(std430, set = SEA_SET, binding = 0) SEA_ACCESS buffer SeaSumBlock { int sum[]; };
layout(std430, set = SEA_SET, binding = 1) SEA_ACCESS buffer SeaRaftBlock {
    vec4 body[SEA_BODIES];  // middle of its iron, and how much of that is still together
    uint rafts, seaPad[3];
    SeaRaft raft[];
};
layout(std430, set = SEA_SET, binding = 2) SEA_ACCESS buffer SeaKnotBlock { SeaKnot sea[]; };
layout(std430, set = SEA_SET, binding = 3) SEA_ACCESS buffer SeaNearBlock { uint near_[]; };

// Fine enough for heights to 3 km, and 16,000 of the hottest or farthest particles fit into a cell of whole numbers. Rock
// piled up as high as a sea is looked for has some hundreds there.
const float SUM_UNIT = 2048.0;

float seaSize(uint k) { return max(fr.world[k].x, 0.05); }
// Theia is a body of its own until her core has reached Earth's.
bool seaThere(uint k) { return body[k].w > 0.0 && (k == 0u || distance(body[0].xyz, body[1].xyz) > fr.world[0].y + fr.world[1].y); }
// Which body a point belongs to, and where it is from the middle of that.
uint seaOf(vec3 p, out vec3 d) {
    d = p - body[0].xyz;
    vec3 other = p - body[1].xyz;
    if (!seaThere(1u) || length(d) * seaSize(1u) <= length(other) * seaSize(0u)) return 0u;
    d = other;
    return 1u;
}
// How far apart particles are.
float seaGrain() { return fr.world[0].z; }
// The surface is measured in cells about as wide as particles are apart, so that nearly each has one on top.
uint seaCells(uint k) { return uint(clamp(1.5708 * seaSize(k) / seaGrain(), 16.0, float(SEA_CELLS))); }
uint seaCell(uint k, vec3 way, out vec3 middle) {
    vec2 p;
    uint side = sideOf(way, p), cells = seaCells(k);
    uvec2 c = min(uvec2(max(p, vec2(0.0)) * float(cells)), uvec2(cells - 1u));
    middle = wayTo(side, (vec2(c) + 0.5) / float(cells));
    return ((k * 6u + side) * SEA_CELLS + c.y) * SEA_CELLS + c.x;
}
uint seaRegion(uint k, vec3 way) {
    vec2 p;
    uint side = sideOf(way, p);
    uvec2 c = min(uvec2(max(p, vec2(0.0)) * float(SEA_REGIONS)), uvec2(SEA_REGIONS - 1u));
    return ((k * 6u + side) * SEA_REGIONS + c.y) * SEA_REGIONS + c.x;
}
// Two ways along the ground.
void alongGround(vec3 way, out vec3 a, out vec3 b) {
    a = normalize(cross(abs(way.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0), way));
    b = cross(way, a);
}

#ifndef SIDES_GLSL
#define SIDES_GLSL
// The six sides of a box around a planet, in the order of a cube map. Places on a side go from 0 to 1, even in angle.
uint sideOf(vec3 d, out vec2 p) {
    vec3 a = abs(d);
    uint side = a.x >= a.y && a.x >= a.z ? (d.x > 0.0 ? 0u : 1u) : a.y >= a.z ? (d.y > 0.0 ? 2u : 3u) : (d.z > 0.0 ? 4u : 5u);
    p = side == 0u ? vec2(-d.z, -d.y) / a.x : side == 1u ? vec2(d.z, -d.y) / a.x : side == 2u ? vec2(d.x, d.z) / a.y :
        side == 3u ? vec2(d.x, -d.z) / a.y : side == 4u ? vec2(d.x, -d.y) / a.z : vec2(-d.x, -d.y) / a.z;
    p = atan(p) / 0.785398 * 0.5 + 0.5;
    return side;
}
vec3 wayTo(uint side, vec2 p) {
    p = tan((p * 2.0 - 1.0) * 0.785398);
    return normalize(side == 0u ? vec3(1.0, -p.y, -p.x) : side == 1u ? vec3(-1.0, -p.y, p.x) : side == 2u ? vec3(p.x, 1.0, p.y) :
                     side == 3u ? vec3(p.x, -1.0, -p.y) : side == 4u ? vec3(p.x, -p.y, 1.0) : vec3(-p.x, -p.y, -1.0));
}
#endif

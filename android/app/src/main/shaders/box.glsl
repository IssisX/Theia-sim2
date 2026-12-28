// The way from the center of a box to a dot on one of its six sides, in the order that a cube map wants them.
vec3 wayOf(ivec3 at, int size) {
    vec2 p = (vec2(at.xy) + 0.5) / float(size) * 2.0 - 1.0;
    vec3 way = at.z == 0 ? vec3(1.0, -p.y, -p.x) : at.z == 1 ? vec3(-1.0, -p.y, p.x) : at.z == 2 ? vec3(p.x, 1.0, p.y) :
               at.z == 3 ? vec3(p.x, -1.0, -p.y) : at.z == 4 ? vec3(p.x, -p.y, 1.0) : vec3(-p.x, -p.y, -1.0);
    return normalize(way);
}

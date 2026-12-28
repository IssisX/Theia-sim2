// What the surface of a young planet is made of, as functions of a place on a ball of radius 1: slabs of crust with lava
// in the cracks between them, highlands, craters, lava lakes. Only world_bake.comp uses it, once for every planet.
uint mixed(uint h) {
    h = (h ^ (h >> 16)) * 0x7FEB352Du;
    h = (h ^ (h >> 15)) * 0x846CA68Bu;
    return h ^ (h >> 16);
}
uint hashAt(ivec3 c, uint seed) {
    return mixed(seed ^ (uint(c.x) * 0x8DA6B343u) ^ (uint(c.y) * 0xD8163841u) ^ (uint(c.z) * 0xCB1AB31Fu));
}
vec3 three(uint h) { return vec3(h & 1023u, (h >> 10) & 1023u, (h >> 20) & 1023u) / 1023.0; }  // 0 to 1

// Smooth random hills around 0, one per unit, up to about 1 high.
float hill(uint h, vec3 to) { return dot(three(h) * 2.0 - 1.0, to); }
float hills(vec3 p, uint seed) {
    vec3 c = floor(p), f = p - c;
    ivec3 i = ivec3(c);
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    vec2 e = vec2(0.0, 1.0);
    ivec2 n = ivec2(0, 1);
    float a = mix(hill(hashAt(i, seed), f), hill(hashAt(i + n.yxx, seed), f - e.yxx), u.x);
    float b = mix(hill(hashAt(i + n.xyx, seed), f - e.xyx), hill(hashAt(i + n.yyx, seed), f - e.yyx), u.x);
    float g = mix(hill(hashAt(i + n.xxy, seed), f - e.xxy), hill(hashAt(i + n.yxy, seed), f - e.yxy), u.x);
    float d = mix(hill(hashAt(i + n.xyy, seed), f - e.xyy), hill(hashAt(i + n.yyy, seed), f - e.yyy), u.x);
    return 1.3 * mix(mix(a, b, u.y), mix(g, d, u.y), u.z);
}
// Hills on hills, each half as wide.
float layered(vec3 p, int layers, float rough, uint seed) {
    float sum = 0.0, high = 1.0, all = 0.0;
    for (int k = 0; k < layers; ++k) {
        sum += high * hills(p, seed + uint(k) * 101u);
        all += high;
        high *= rough;
        p = p * 2.03 + vec3(1.7, -3.1, 0.9);
    }
    return sum / all;
}
// The same with sharp crests, from 0 to 1.
float crests(vec3 p, int layers, uint seed) {
    float sum = 0.0, high = 1.0, all = 0.0, last = 1.0;
    for (int k = 0; k < layers; ++k) {
        float c = 1.0 - abs(hills(p, seed + uint(k) * 77u)) * 1.6;
        c = c * c * last;
        sum += high * c;
        all += high;
        last = clamp(c * 1.6, 0.0, 1.0);
        high *= 0.52;
        p = p * 2.07 + vec3(-2.3, 1.9, 4.1);
    }
    return sum / all;
}
vec3 swirl(vec3 p, uint seed) { return vec3(hills(p, seed), hills(p + 17.3, seed + 5u), hills(p - 29.1, seed + 9u)); }

// Broken into pieces: how far it is to the edge of the piece this place lies in (one piece is about 1 wide), and which
// piece that is.
struct Piece { float edge; uint id; };
Piece pieceAt(vec3 p, uint seed) {
    ivec3 c = ivec3(floor(p));
    vec3 f = p - vec3(c), mine = vec3(0.0);
    float best = 1e9;
    uint id = 0u;
    for (int k = 0; k < 27; ++k) {
        ivec3 n = ivec3(k % 3, (k / 3) % 3, k / 9) - 1;
        uint h = hashAt(c + n, seed);
        vec3 to = vec3(n) + three(h) - f;
        float d = dot(to, to);
        if (d < best) {
            best = d;
            mine = to;
            id = h;
        }
    }
    float edge = 1e9;
    for (int k = 0; k < 27; ++k) {
        ivec3 n = ivec3(k % 3, (k / 3) % 3, k / 9) - 1;
        vec3 to = vec3(n) + three(hashAt(c + n, seed)) - f, across = to - mine;
        float w = dot(across, across);
        if (w > 1e-6) edge = min(edge, dot(0.5 * (mine + to), across) * inversesqrt(w));
    }
    return Piece(edge, mixed(id));
}

// Craters about `size` wide on a ball of radius 1. Height and how bright the dust is that they threw out.
vec2 craters(vec3 d, float size, float share, uint seed) {
    float f = 1.0 / size;
    vec3 p = d * f;
    ivec3 c = ivec3(floor(p));
    vec2 sum = vec2(0.0);
    for (int k = 0; k < 27; ++k) {
        ivec3 n = c + ivec3(k % 3, (k / 3) % 3, k / 9) - 1;
        uint h = hashAt(n, seed);
        vec3 r = three(h), at = vec3(n) + 0.2 + 0.6 * three(mixed(h));
        float far = length(at);
        if (r.x > share || abs(far - f) > 0.5) continue;
        at *= f / far;  // onto the ball, or it would be cut at any height
        float wide = mix(0.16, 0.42, r.y * r.y), x = length(p - at) / wide;
        if (x > 2.6) continue;
        float bowl = x < 1.0 ? mix(-1.0, 0.0, smoothstep(0.35, 1.0, x)) : 0.0;
        float rim = exp(-(x - 1.0) * (x - 1.0) / 0.035), blanket = x > 1.0 ? exp(-(x - 1.0) * 2.6) : 0.0;
        float peak = wide > 0.3 ? exp(-x * x / 0.03) * 0.45 : 0.0, worn = mix(0.35, 1.0, r.z);
        sum.x += worn * wide * (0.62 * bowl + 0.42 * rim + 0.10 * blanket + peak);
        sum.y += worn * (1.0 - smoothstep(1.0, 2.6, x)) * (x < 1.0 ? 0.35 : blanket);
    }
    return sum * vec2(size, 1.0);
}

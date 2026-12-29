// The sky behind a scene with stars, always the same one. Needs noise.glsl.

// The galaxy as it lies in the scene: the way to its middle, along its disc from there, and to its north pole. It runs
// across the picture that a scene begins with.
const vec3 GALAXY_X = vec3(0.113402, 0.993024, -0.032293), GALAXY_Y = vec3(-0.824504, 0.075922, -0.560740), GALAXY_Z = vec3(-0.554377, 0.090215, 0.827362);
vec3 worldToGalaxy(vec3 d) { return vec3(dot(d, GALAXY_X), dot(d, GALAXY_Y), dot(d, GALAXY_Z)); }
vec3 galaxyToWorld(vec3 g) { return g.x * GALAXY_X + g.y * GALAXY_Y + g.z * GALAXY_Z; }

uvec3 mixed(uvec3 v) {  // pcg3d, Jarzynski and Olano 2020
    v = v * 1664525u + 1013904223u;
    v += v.yzx * v.zxy;
    v ^= v >> 16u;
    v += v.yzx * v.zxy;
    return v;
}
vec3 random3(ivec3 cell) { return vec3(mixed(uvec3(cell + 4096)) >> 8) / 16777215.0; }

// Smooth lumps, one per unit, about -0.7 to 0.7.
float slope(ivec3 cell, vec3 to) { return dot(random3(cell) * 2.0 - 1.0, to); }
float lumps(vec3 p) {
    ivec3 i = ivec3(floor(p)), e = ivec3(0, 1, 0);
    vec3 f = p - vec3(i), u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    return mix(mix(mix(slope(i, f), slope(i + e.yxx, f - vec3(e.yxx)), u.x),
                   mix(slope(i + e.xyx, f - vec3(e.xyx)), slope(i + e.yyx, f - vec3(e.yyx)), u.x), u.y),
               mix(mix(slope(i + e.xxy, f - vec3(e.xxy)), slope(i + e.yxy, f - vec3(e.yxy)), u.x),
                   mix(slope(i + e.xyy, f - vec3(e.xyy)), slope(i + e.yyy, f - vec3(e.yyy)), u.x), u.y), u.z);
}
// Lumps on lumps, `rough`: how much of its size each level keeps.
float cloudy(vec3 p, int levels, float rough) {
    const mat3 turn = mat3(0.36, 0.48, -0.80, -0.80, 0.60, 0.0, 0.48, 0.64, 0.60);
    float sum = 0.0, size = 1.0;
    for (int k = 0; k < levels; ++k) {
        sum += size * lumps(p);
        p = turn * p * 2.03 + 17.3;
        size *= rough;
    }
    return sum;
}
// The same with sharp crests, 0 to 1.
float crests(vec3 p, int levels, float rough) {
    const mat3 turn = mat3(0.36, 0.48, -0.80, -0.80, 0.60, 0.0, 0.48, 0.64, 0.60);
    float sum = 0.0, size = 1.0, all_ = 0.0;
    for (int k = 0; k < levels; ++k) {
        float c = 1.0 - min(abs(lumps(p)) * 2.4, 1.0);
        sum += size * c * c;
        all_ += size;
        p = turn * p * 2.03 + 17.3;
        size *= rough;
    }
    return sum / all_;
}

// The light of the Milky Way from the way `g` in the galaxy: a disc of stars seen from inside, thicker around its middle,
// with clouds of dust before it.
vec3 milkyWay(vec3 g) {
    vec3 bend = vec3(cloudy(g * 2.1 + 3.7, 3, 0.5), cloudy(g * 2.1 + 41.0, 3, 0.5), cloudy(g * 2.1 + 77.0, 3, 0.5));
    float near = 0.5 + 0.5 * g.x, up = g.z + 0.034 * bend.x;
    // Stars.
    float disc = exp(-abs(up) / mix(0.062, 0.110, near * near)) * (0.30 + 0.80 * near * near);
    float wide = exp(-up * up / 0.060) * (0.35 + 0.65 * near);
    float middle = exp(-sqrt(max(2.0 - 2.0 * g.x, 0.0) * 11.0 + up * up * 75.0));
    float clouds = clamp(0.60 + 1.35 * cloudy(vec3(g.xy * 4.3, g.z * 7.0) + bend, 7, 0.58), 0.0, 2.4);
    float knots = crests(vec3(g.xy * 9.0, g.z * 13.0) + 2.0 * bend, 6, 0.62);
    vec3 light = vec3(0.66, 0.79, 1.00) * (disc * clouds * (0.45 + 1.1 * knots)) + vec3(0.60, 0.66, 0.84) * (0.07 * wide * clouds) +
                 vec3(1.00, 0.74, 0.46) * (2.6 * middle * (0.45 + 0.55 * clouds));
    // Dust: a torn lane right in the plane, and thin veils that reach farther up.
    float rift = up - 0.010 - 0.022 * sin(3.0 * g.y + 1.0) - 0.024 * bend.y;
    float lane = cloudy(vec3(g.xy * 5.2, g.z * 15.0) + 1.7 * bend + 9.0, 8, 0.60);
    float dust = 3.0 * smoothstep(-0.30, 0.60, lane + 0.36 - 6.0 * abs(rift)) * exp(-rift * rift * 230.0);
    float veil = crests(vec3(g.xy * 6.0, g.z * 10.0) + 2.4 * bend + 23.0, 7, 0.62);
    dust += 1.9 * smoothstep(0.42, 0.85, veil) * exp(-abs(up) * 9.0);
    light *= exp(-dust * vec3(0.70, 1.00, 1.45) * (0.55 + 0.45 * near));
    // Gas that young stars make glow.
    float glow = smoothstep(0.34, 0.74, cloudy(g * 7.0 + 60.0, 3, 0.5) + 0.22) * exp(-up * up * 420.0) * (0.35 + 0.9 * cloudy(g * 30.0 + bend * 6.0, 5, 0.62) + 0.4);
    light += vec3(0.90, 0.20, 0.27) * max(glow, 0.0) * 0.30;
    light *= 0.34;
    return light / (1.0 + 0.9 * max(light.r, light.b));
}

// Where a way meets a box around the eye: on which side, 0 to 5, and where on it, -1 to 1 each way.
struct Side { int which; vec2 at; float near; };  // near: how much smaller an angle there is than its length on that side, to the edges
Side sideOf(vec3 d) {
    vec3 a = abs(d);
    vec4 to = a.x >= a.y && a.x >= a.z ? vec4(d.yz, d.x, 0.0) : a.y >= a.z ? vec4(d.xz, d.y, 2.0) : vec4(d.xy, d.z, 4.0);
    vec2 at = to.xy / abs(to.z);
    return Side(int(to.w) + (to.z > 0.0 ? 1 : 0), at, 1.0 / (1.0 + dot(at, at)));
}

// Each side is cut into cells, and some cells have a star. `sharp`: one over how wide a dot of the picture is there, as an angle,
// `fine`: how much wider than one of the display that is, one over its square, `steep`: how much rarer bright ones are than faint ones.
vec3 starsAt(Side s, float cells, float share, float steep, float sharp, float fine) {
    vec2 g = (s.at * 0.5 + 0.5) * cells, cell = floor(g);
    uvec3 bits = mixed(uvec3(uvec2(cell) + 4096u, uint(s.which + int(cells) * 8 + 4096)));  // the upper half of each: whether there is one, how bright, of which color
    vec3 one = vec3(bits >> 16u) * (1.0 / 65535.0);
    if (one.x > share) return vec3(0.0);
    vec2 to = (cell + 0.15 + 0.7 / 65535.0 * vec2(bits.xy & 0xFFFFu)) * (2.0 / cells) - 1.0 - s.at;
    float over = s.at.x * to.y - s.at.y * to.x, x2 = (dot(to, to) + over * over) * (1.5625 * s.near * s.near * sharp * sharp);
    if (x2 > 324.0) return vec3(0.0);  // most of the sky is empty
    float bright = 0.06 + 2.6 * pow(one.y, steep);
    // Most look white. A few are plainly red, orange or blue.
    vec3 tint = one.z < 0.16 ? vec3(1.0, 0.56, 0.30) : one.z < 0.42 ? vec3(1.0, 0.82, 0.62) : one.z < 0.72 ? vec3(1.0, 0.97, 0.94) : vec3(0.62, 0.77, 1.0);
    // The brightest have a faint glow around them.
    float shape = exp(-x2) + 0.010 * max(bright - 0.5, 0.0) / (0.3 + 0.12 * x2) * exp(-0.012 * x2);
    return tint * (bright * fine * shape);  // however wide it is drawn, its light stays the same
}

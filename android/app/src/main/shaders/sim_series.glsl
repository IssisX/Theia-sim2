// The pull of distant masses as a Taylor series around a center: one series serves everything near there.
// Row 0: pull, potential. Then the derivatives of the pull, row 1: xx xy xz yy, row 2: yz zz xxx xxy,
// row 3: xxz xyy xyz xzz, row 4: yyy yyz yzz zzz.
struct Series { vec4 row[SERIES_ROWS]; };

// It serves when the radii of mass and receiver add up to less than this share of their distance.
const float GROUP_REACH = 0.65, LEAF_REACH = 0.7;

// Its error for a mass M at distance R is about 4 M r^3 / R^5 at the rim of a receiver of radius r. Where matter
// is spread thin, r is large and that adds up, so a cell has to stay below this share of the usual pull there.
const float SERIES_ERROR = 2e-4;

// The largest M / R^5 a receiver takes: around `center`, with particle i, which lay at `before` a cycle ago. A single
// particle has no radius and takes them all.
float heaviest(vec3 center, float radius, uint before) {
    vec3 d = center - nodeA(cfg.nodeCount - 1u).xyz;
    float all = cfg.totalMass / (dot(d, d) + 1.5);
    float r = max(radius, 1e-3);
    return SERIES_ERROR * max(length(grav[before].xyz), all) / (r * r * r);
}

// Where particle i's data from before this cycle's sort is. pc.a = 1: it was sorted.
uint placeBefore(uint i) { return pc.a == 1u ? order[i] : i; }

// Four tree nodes side by side.
#ifdef GALAXIES
struct Cells { vec4 x, y, z, open2, m, xx, xy, xz, yy, yz, zz, eps2; };
float ownEps2;  // of whoever is pulled. A pair is as soft as the softer one of the two, or it would not pull itself along
#define EPS2(c) max((c).eps2, vec4(ownEps2))
#else
struct Cells { vec4 x, y, z, open2, m, xx, xy, xz, yy, yz, zz; };
#define EPS2(c) cfg.eps2
#endif

Cells loadCells(uvec4 k) {
    vec4 a0 = nodeA(k.x), a1 = nodeA(k.y), a2 = nodeA(k.z), a3 = nodeA(k.w);
    uvec4 b0 = nodeB(k.x), b1 = nodeB(k.y), b2 = nodeB(k.z), b3 = nodeB(k.w);
    Cells c;
    c.x = vec4(a0.x, a1.x, a2.x, a3.x);
    c.y = vec4(a0.y, a1.y, a2.y, a3.y);
    c.z = vec4(a0.z, a1.z, a2.z, a3.z);
    c.open2 = vec4(a0.w, a1.w, a2.w, a3.w);
    c.m = uintBitsToFloat(uvec4(b0.x, b1.x, b2.x, b3.x));
    vec4 scale = c.m * c.open2 * (2.0 / (cfg.invTheta * cfg.invTheta));  // see packMoments
    ivec4 q = ivec4(b0.y, b1.y, b2.y, b3.y);
    scale /= 32767.0;
    c.xx = scale * vec4((q << 16) >> 16);
    c.xy = scale * vec4(q >> 16);
    q = ivec4(b0.z, b1.z, b2.z, b3.z);
    c.xz = scale * vec4((q << 16) >> 16);
    c.yy = scale * vec4(q >> 16);
    q = ivec4(b0.w, b1.w, b2.w, b3.w);
    c.yz = scale * vec4((q << 16) >> 16);
    c.zz = scale * vec4(q >> 16);
#ifdef GALAXIES
    c.eps2 = mix(vec4(cfg.eps2), vec4(cfg.darkEps2), notEqual(uvec4(b0.x, b1.x, b2.x, b3.x) & 1u, uvec4(0u)));  // see markDark
#endif
    return c;
}

float sum(vec4 v) { return dot(v, vec4(1.0)); }

// Adds the cells to the series around `center`, each `on` times (0 or 1).
void addCells(inout Series s, Cells c, vec3 center, vec4 on) {
    vec4 dx = center.x - c.x, dy = center.y - c.y, dz = center.z - c.z;
    vec4 ir2 = 1.0 / (dx * dx + dy * dy + dz * dz + EPS2(c));
    vec4 ir = on * sqrt(ir2);  // a factor of every term below
    vec4 ir3 = ir * ir2, ir5 = ir3 * ir2, ir7 = ir5 * ir2, ir9 = ir7 * ir2;
    vec4 qx = c.xx * dx + c.xy * dy + c.xz * dz;
    vec4 qy = c.xy * dx + c.yy * dy + c.yz * dz;
    vec4 qz = c.xz * dx + c.yz * dy + c.zz * dz;
    vec4 dqd = dx * qx + dy * qy + dz * qz;
    vec4 p = c.m * ir3 + 2.5 * dqd * ir7;
    s.row[0] += vec4(sum(qx * ir5 - dx * p), sum(qy * ir5 - dy * p), sum(qz * ir5 - dz * p), -sum(c.m * ir + 0.5 * dqd * ir5));
    vec4 e = 3.0 * c.m * ir5 + 17.5 * dqd * ir9;
    vec4 f = -5.0 * ir7;
    s.row[1] += vec4(sum((e * dx + 2.0 * f * qx) * dx + c.xx * ir5 - p), sum(e * dx * dy + f * (qx * dy + qy * dx) + c.xy * ir5),
                     sum(e * dx * dz + f * (qx * dz + qz * dx) + c.xz * ir5), sum((e * dy + 2.0 * f * qy) * dy + c.yy * ir5 - p));
    vec4 t = -15.0 * c.m * ir7, u = 3.0 * c.m * ir5;
    vec4 tx = t * dx * dx + u, ty = t * dy * dy + u, tz = t * dz * dz + u;
    s.row[2] += vec4(sum(e * dy * dz + f * (qy * dz + qz * dy) + c.yz * ir5), sum((e * dz + 2.0 * f * qz) * dz + c.zz * ir5 - p),
                     sum((tx + 2.0 * u) * dx), sum(tx * dy));
    s.row[3] += vec4(sum(tx * dz), sum(ty * dx), sum(t * dx * dy * dz), sum(tz * dx));
    s.row[4] += vec4(sum((ty + 2.0 * u) * dy), sum(ty * dz), sum(tz * dy), sum((tz + 2.0 * u) * dz));
}

// Pull and potential at `d` from the center.
vec4 seriesAt(Series s, vec3 d) {
    vec4 j = s.row[1], k = s.row[2], t = s.row[3], u = s.row[4];
    vec3 grad = vec3(dot(j.xyz, d), dot(vec3(j.y, j.w, k.x), d), dot(vec3(j.z, k.x, k.y), d));
    vec3 square = 0.5 * d * d, mixed = d.yxx * d.zzy;
    vec3 bend = vec3(dot(vec3(k.z, t.y, t.w), square) + dot(vec3(t.z, t.x, k.w), mixed),
                     dot(vec3(k.w, u.x, u.z), square) + dot(vec3(u.y, t.z, t.y), mixed),
                     dot(vec3(t.x, u.y, u.w), square) + dot(vec3(u.z, t.w, t.z), mixed));
    return vec4(s.row[0].xyz + grad + bend, s.row[0].w - dot(d, s.row[0].xyz + 0.5 * grad + bend / 3.0));
}

// The same series around a center `d` further on.
Series shifted(Series s, vec3 d) {
    vec4 k = s.row[2], t = s.row[3], u = s.row[4];
    Series r = s;
    r.row[0] = seriesAt(s, d);
    r.row[1] += vec4(dot(vec3(k.z, k.w, t.x), d), dot(vec3(k.w, t.y, t.z), d), dot(vec3(t.x, t.z, t.w), d), dot(vec3(t.y, u.x, u.y), d));
    r.row[2].xy += vec2(dot(vec3(t.z, u.y, u.z), d), dot(vec3(t.w, u.z, u.w), d));
    return r;
}

Series noSeries() {
    Series s;
    for (uint r = 0u; r < SERIES_ROWS; ++r) s.row[r] = vec4(0.0);
    return s;
}

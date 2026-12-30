// Where the tides, or a blow, draw the skin of a planet out, its crust cannot follow: it breaks into plates, and lava
// shines from the gaps between them. A plate keeps its size, so the gaps take up all that the skin gains, and they open
// across the pull and not along it. Needs crust.glsl.

const float RIFT_DEEP = 0.030;  // the deepest gap, in radii of the planet
// Drawn out by less than that share it holds. The bulge of a planet that turns fast is only known roughly.
float crustBears() { return 0.05 + 0.4 * max(fr.bulge[whose].x - 1.0, 0.0); }

// The middle of a plate lies anywhere in its box, three boxes in a row at once. `h`: what tells the boxes apart.
uvec3 stirred(uvec3 h) {
    h = (h ^ (h >> 15)) * 0x7FEB352Du;
    return h ^ (h >> 16);
}
vec3 tenth(uvec3 h, int from) { return vec3((h >> from) & 1023u) / 1023.0; }

// By how much gaps open for that: not at all at first, and for all of it once the crust has given way.
vec3 opened(vec3 grown) { return grown * smoothstep(vec3(crustBears()), vec3(2.0 * crustBears()), grown); }

// By how much a line across a seam has grown since the planet was whole and only its own turning made it bulge, see
// `bulge`. `way`: that line at home, 1 long and along the ground, `out_`: from slopes at home to slopes here.
vec3 slim() { vec2 b = max(fr.bulge[whose].xy, vec2(0.1)); return 1.0 / vec3(b.xx, b.y); }
float grownAcross(mat3 out_, vec3 way) { return length(way * slim()) / max(length(out_ * way), 0.2) - 1.0; }

// The same across the seam that opens most there. `up`: straight out.
float grownMost(mat3 out_, vec3 up) {
    vec3 a = normalize(abs(up.z) < 0.7 ? vec3(up.y, -up.x, 0.0) : vec3(0.0, up.z, -up.y)), b = cross(up, a);
    vec3 x = out_ * a, y = out_ * b, u = a * slim(), v = b * slim();
    // The least of |out_ way|^2 / |slim way|^2 over all ways along the ground.
    float uv = dot(u, v), xy = dot(x, y), p = max(dot(u, u) * dot(v, v) - uv * uv, 1e-6);
    float q = 0.5 * (dot(x, x) * dot(v, v) + dot(y, y) * dot(u, u)) - xy * uv, r = dot(x, x) * dot(y, y) - xy * xy;
    return inversesqrt(max((q - sqrt(max(q * q - p * r, 0.0))) / p, 0.04)) - 1.0;
}

// How slopes turn there: by half as the net has it, which knows the place but trembles with its particles, and by half as
// the planet does as a whole, as long as there is one.
mat3 calmed(mat3 out_) {
    uint f = fitOf(whose << 1);
    return out_ + (mat3(fit[f + 4u].xyz, fit[f + 5u].xyz, fit[f + 6u].xyz) - out_) * (0.5 * smoothstep(0.3, 0.8, wholeShare(f)));
}

struct Rift {
    float open_;    // whether this is in a gap, 0 to 1
    float deep;     // how far down it the ray goes, 0 to 1
    float middle;   // how far from its walls that is, 0 to 1
    float light;    // of the lava in it, on the plates beside it
};

// `q`: place on the round planet of radius 1, `ray`: the way of the look there, `fine`: size of a dot, `pieces`: plates to a
// radius, `much`: share of the growth that goes into gaps between plates of that size,
// `least`: growth across any seam, as plates that move on one side come loose all around.
Rift riftAt(vec3 q, vec3 ray, float fine, mat3 out_, float pieces, float much, float least, uint seed) {
    vec3 p = q * pieces, up = normalize(q);
    vec3 c = floor(p), f = p - c;
    // The nearest three middles among the boxes around: how far, and in the last five bits which box.
    const uvec3 APART = uvec3(0x8DA6B343u, 0xD8163841u, 0xCB1AB31Fu);
    uvec3 best = uvec3(~0u), corner = uvec3(ivec3(c) - 1) * APART, row = seed ^ (corner.x + uvec3(0u, APART.x, 2u * APART.x));
    for (uint k = 0u; k < 9u; ++k) {
        uvec2 n = uvec2(0x24924u, 0x2A540u) >> (2u * k) & 3u, side = corner.yz + n * APART.yz;
        uvec3 h = stirred(row ^ side.x ^ side.y);
        vec3 x = tenth(h, 0) + vec3(-1.0, 0.0, 1.0) - f.x, y = tenth(h, 10) + (float(n.x) - 1.0 - f.y), z = tenth(h, 20) + (float(n.y) - 1.0 - f.z);
        uvec3 d = uvec3(min(x * x + y * y + z * z, 3.9) * 33554432.0) << 5 | (uvec3(0u, 1u, 2u) + 3u * k);
        for (int i = 0; i < 3; ++i) {
            uint far = max(best.x, d[i]);
            best = uvec3(min(best.x, d[i]), min(best.y, far), min(best.z, max(best.y, far)));
        }
    }
    // Where they are, from here.
    best &= 31u;
    uvec3 along = best % 3u, over = best / 3u % 3u, on = best / 9u;
    uvec3 h = stirred(seed ^ (corner.x + along * APART.x) ^ (corner.y + over * APART.y) ^ (corner.z + on * APART.z));
    mat3 mid = transpose(mat3(tenth(h, 0) + vec3(along) - 1.0 - f.x, tenth(h, 10) + vec3(over) - 1.0 - f.y, tenth(h, 20) + vec3(on) - 1.0 - f.z));
    vec3 a = mid[0], b = mid[1], g = mid[2];
    float da = dot(a, a), db = dot(b, b), dg = dot(g, g);
    // The three seams that meet where these plates do, each as it lies on the ground.
    vec3 ab = b - a, ag = g - a, bg = g - b;
    ab -= up * dot(ab, up);
    ag -= up * dot(ag, up);
    bg -= up * dot(bg, up);
    vec3 far = max(vec3(length(ab), length(ag), length(bg)), 0.2);
    ab /= far.x;
    ag /= far.y;
    bg /= far.z;
    vec3 grown = max(opened(vec3(grownAcross(out_, ab), grownAcross(out_, ag), grownAcross(out_, bg))), least) * much;
    vec3 half_ = 0.5 * min(far, 1.2) * grown / (1.0 + grown);
    // A gap goes on where another one does. Without one it ends in a point.
    float meet = max(min(half_.x, half_.y), min(max(half_.x, half_.y), half_.z));
    float first = mix(meet, half_.x, smoothstep(0.0, 0.7, dg - da)), second = mix(meet, half_.y, smoothstep(0.0, 0.7, dg - da));
    float in_ = first - 0.5 * (db - da) / far.x, other = second - 0.5 * (dg - da) / far.y, wide = first;
    vec3 across = ab;
    if (other > in_) { in_ = other; wide = second; across = ag; }
    in_ /= pieces;
    wide /= pieces;
    Rift r = Rift(0.0, 0.0, 0.0, 0.0);
    if (wide <= 1e-5) return r;
    r.open_ = clamp(in_ / fine + 0.5, 0.0, 1.0) * min(2.0 * wide / fine, 1.0);
    r.light = exp(min(in_, 0.0) / (wide + 0.006)) * min(wide / 0.012, 1.0);
    // Down the gap: the look meets a wall, or the lava on the floor.
    float down = max(-dot(ray, up), 0.08), floor_ = min(2.2 * wide, RIFT_DEEP), slide = dot(ray, across) / down * floor_;
    float at = max(in_, 0.0) - wide, to = at + slide;  // from the middle of it, 0, to the wall behind, `wide`
    float meets = to > wide ? (wide - at) / slide : to < -wide ? (-wide - at) / slide : 1.0;
    r.deep = clamp(meets, 0.0, 1.0);
    r.middle = 1.0 - clamp(abs(to) / wide, 0.0, 1.0);
    return r;
}

// The ground `c` with what has opened in it. `q`, `ray`, `fine`, `out_`: as above, `grown`: by how much the skin has at most,
// `kelvin`: of the rock, `tone`: how light it is.
vec3 cracked(vec3 c, vec3 q, vec3 ray, float fine, mat3 out_, float grown, float kelvin, float tone) {
    grown = opened(vec3(grown)).x;
    // Seams are no straight lines.
    float lod = log2(float(textureSize(earthPaint, 0).x) * (theia ? 0.5 : 1.0));
    q += 0.10 * slopesAt(q, max(lod - 5.0, 0.0)).xyz + 0.030 * slopesAt(q, max(lod - 7.0, 0.0)).xyz + 0.010 * slopesAt(q, max(lod - 8.0, 0.0)).xyz;
    Rift r = Rift(0.0, 0.0, 0.0, 0.0);
    [[dont_unroll]] for (int k = 0; k < (fine < 0.012 ? 2 : 1); ++k) {  // large plates, and small ones within them
        Rift o = riftAt(q, ray, fine, out_, k == 0 ? 3.2 : 9.0, k == 0 ? 0.9 : 0.6, 0.13 * grown, 23u + 60u * uint(k) + whose);
        if (o.open_ > r.open_) r = Rift(o.open_, o.deep, o.middle, max(o.light, r.light));
        r.light = max(r.light, o.light);
    }
    // The walls are rock, dark at the top and red further down. Lava stiffens from its edges on, and tears in the middle.
    float melt = r.deep < 1.0 ? 0.0 : smoothstep(0.0, 0.9, r.middle + 0.8 * (tone - 0.45)), red = r.deep * r.deep;
    melt *= melt;
    vec4 g = sampleRamp(RAMP_BLACKBODY, kelvin * mix(mix(0.50, 1.0, red), 1.58, melt) / RAMP_MAX_KELVIN);
    c += rockTint() * vec3(1.0, 0.30, 0.06) * (0.4 * (0.2 + tone) * r.light);
    vec3 lava = g.rgb * g.w, wall = vec3(0.0);
    if (painted()) dye(dyed, wall, lava);
    return mix(c, lava * mix(0.9 * red, 3.2, melt) + rockTint() * (0.02 * (1.0 - melt)), r.open_);
}

// The net over each layer of the planets as the particles hold it, see core/net.h and world_net.comp. Needs world.glsl.
layout(std430, set = 0, binding = NET_BINDING) readonly buffer NetBlock { uint net[]; };
layout(std430, set = 0, binding = KNOT_BINDING) readonly buffer KnotBlock { NetKnot knot[]; };
layout(std430, set = 0, binding = CORNER_BINDING) readonly buffer CornerBlock { uint corner[]; };

// The cell that a way from the center goes through, as its place in `corner`, and how far across it.
uint cellOf(vec3 d, uvec4 part_, out vec2 across) {
    vec3 a = abs(d);
    uint side = a.x >= a.y && a.x >= a.z ? (d.x > 0.0 ? 0u : 1u) : a.y >= a.z ? (d.y > 0.0 ? 2u : 3u) : (d.z > 0.0 ? 4u : 5u);
    vec2 p = side == 0u ? vec2(-d.z, -d.y) / a.x : side == 1u ? vec2(d.z, -d.y) / a.x : side == 2u ? vec2(d.x, d.z) / a.y :
             side == 3u ? vec2(d.x, -d.z) / a.y : side == 4u ? vec2(d.x, -d.y) / a.z : vec2(-d.x, -d.y) / a.z;
    p = (atan(p) / 0.785398 * 0.5 + 0.5) * float(part_.w);
    uvec2 c = min(uvec2(max(p, vec2(0.0))), uvec2(part_.w - 1u));
    across = clamp(p - vec2(c), 0.0, 1.0);
    return part_.z + ((side * part_.w + c.y) * part_.w + c.x) * 6u;
}

// How far a particle is from where the skin above it would have it, and how closed that skin is there.
vec3 strayed(uint kind, vec3 p, vec3 home_, out float closed) {
    uvec4 part_ = fr.net[kind];
    closed = 0.0;
    if (part_.w == 0u) return vec3(0.0);
    // The particle in the very middle is below any part of the skin.
    vec3 way = dot(home_, home_) > 1e-8 ? normalize(home_) : vec3(0.0, 0.0, 1.0), skin = vec3(0.0);
    vec2 x;
    uint c = cellOf(way, part_, x);
    uvec4 at = part_.x + uvec4(corner[c], corner[c + 2u], corner[c + 1u], corner[c + 5u]);
    vec4 share = vec4((1.0 - x.x) * (1.0 - x.y), x.x * (1.0 - x.y), (1.0 - x.x) * x.y, x.x * x.y);
    closed = 1.0;
    for (int n = 0; n < 4; ++n) {
        vec4 q = knot[at[n]].at;
        skin += q.xyz * share[n];
        closed = min(closed, q.w);
        for (uint a = 0u; a < 4u; ++a) closed = min(closed, knot[part_.x + net[at[n] * NET_WORDS + 4u + a]].at.w);
    }
    float edge = (kind & 1u) != 0u ? fr.world[kind >> 1].y : fr.world[kind >> 1].x;
    return p - skin - turnedBy(fitOf(kind), home_ - way * edge);
}

// Whether the skin over its planet already shows this particle: cold enough, and as far below skin without a hole as it was
// at home. `sound`: how much it still is a piece of crust, if not. What a cut lays bare is neither.
bool underSkin(uint i, RenderParticle p, out float sound) {
    sound = 0.0;
    if (onCut(p.posH.xyz, ballRadius(lowerHalf(p.attr.y), (p.attr.z & 1u) != 0u))) return false;
    uint kind = p.attr.z & 3u, f = fitOf(kind);
    uvec2 w = home[i];
    vec3 h = homeOf(w);
    float edge = (kind & 1u) != 0u ? fr.world[kind >> 1].y : fr.world[kind >> 1].x, apart = fr.world[kind >> 1].z;
    float deep = max(length(h), 1e-4), usual, missing = missingHeat(kind, w, deep / edge, usual);
    float hotter = (unpackHalf2x16(p.attr.x).x * 1000.0 + missing) / usual;
    sound = (1.0 - smoothstep(1.12, 1.7, hotter)) * condensedShare(lowerHalf(p.attr.y)) * smoothstep(0.12, 0.30, wholeShare(f));
    if (sound <= 0.0) return false;
    float closed, off = length(strayed(kind, p.posH.xyz, h, closed)) / apart;
    sound *= 1.0 - smoothstep(1.4, 3.5, off / (1.0 + 0.4 * (edge - deep) / apart));
    return sound > 0.98 && closed > 0.72;
}

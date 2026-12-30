// The net over each layer of the planets as the particles hold it, see core/net.h and world_net.comp. Needs world.glsl.
layout(std430, set = 0, binding = NET_BINDING) readonly buffer NetBlock { uint net[]; };
layout(std430, set = 0, binding = KNOT_BINDING) readonly buffer KnotBlock { NetKnot knot[]; };
layout(std430, set = 0, binding = CORNER_BINDING) readonly buffer CornerBlock { uint corner[]; };

#include "sides.glsl"

// The cell that a way from the center goes through, as its place in `corner`, and how far across it.
uint cellOf(vec3 d, uvec4 part_, out vec2 across) {
    vec2 p;
    uint side = sideOf(d, p);
    p *= float(part_.w);
    uvec2 c = min(uvec2(max(p, vec2(0.0))), uvec2(part_.w - 1u));
    across = clamp(p - vec2(c), 0.0, 1.0);
    return part_.z + ((side * part_.w + c.y) * part_.w + c.x) * 6u;
}

vec3 homeWay(uint k) { uint o = k * NET_WORDS; return uintBitsToFloat(uvec3(net[o], net[o + 1u], net[o + 2u])); }

// How far a particle is from where the skin above it would have it, and how closed that skin is there. `over`: how much of
// that counts as having left its place below the skin.
vec3 strayed(uint kind, vec3 p, vec3 home_, out float closed, out float over) {
    uvec4 part_ = fr.net[kind];
    closed = over = 0.0;
    if (part_.w == 0u) return vec3(0.0);
    // The particle in the very middle is below any part of the skin.
    vec3 way = dot(home_, home_) > 1e-8 ? normalize(home_) : vec3(0.0, 0.0, 1.0), skin = vec3(0.0);
    vec2 x;
    uint c = cellOf(way, part_, x);
    uvec4 at = part_.x + uvec4(corner[c], corner[c + 2u], corner[c + 1u], corner[c + 5u]);
    vec4 share = vec4((1.0 - x.x) * (1.0 - x.y), x.x * (1.0 - x.y), (1.0 - x.x) * x.y, x.x * x.y);
    closed = 1.0;
    mat4x3 place;
    for (int n = 0; n < 4; ++n) {
        vec4 q = knot[at[n]].at;
        place[n] = q.xyz;
        skin += q.xyz * share[n];
        closed = min(closed, q.w);
        if (!drawnOut(kind >> 1)) for (uint a = 0u; a < 4u; ++a) closed = min(closed, knot[part_.x + net[at[n] * NET_WORDS + 4u + a]].at.w);
    }
    float edge = (kind & 1u) != 0u ? fr.world[kind >> 1].y : fr.world[kind >> 1].x;
    if (drawnOut(kind >> 1)) {  // what is wider there is thinner
        vec3 right = mix(homeWay(at.y) - homeWay(at.x), homeWay(at.w) - homeWay(at.z), x.y), down = mix(homeWay(at.z) - homeWay(at.x), homeWay(at.w) - homeWay(at.y), x.x);
        vec3 was = cross(right, down) * (edge * edge), out_ = cross(mix(place[1] - place[0], place[3] - place[2], x.y), mix(place[2] - place[0], place[3] - place[1], x.x));
        if (dot(was, way) < 0.0) out_ = -out_;
        float is = length(out_);
        out_ /= max(is, 1e-9);
        vec3 off = p - skin + out_ * ((edge - length(home_)) * min(length(was) / max(is, 1e-9), 5.0));
        // Deeper down matter runs ahead or stays behind. It is still below the skin then, only below another part of it.
        over = max(dot(off, out_), length(off) - 0.8 * edge);
        return off;
    }
    vec3 off = p - skin - turnedBy(fitOf(kind), home_ - way * edge);
    over = length(off);
    return off;
}

// Whether the skin over its planet already shows this particle: cold enough, and as far below skin without a hole as it was
// at home. `sound`: how much it still is a piece of crust, if not, `there`: how much it still is where it belongs below that
// skin. What a cut lays bare is neither.
bool underSkin(uint i, RenderParticle p, out float sound, out float there) {
    sound = there = 0.0;
    if (onCut(p.posH.xyz, ballRadius(lowerHalf(p.attr.y), (p.attr.z & 1u) != 0u))) return false;
    uint kind = p.attr.z & 15u, f = fitOf(kind);
    uvec2 w = home[i];
    vec3 h = homeOf(w);
    float edge = (kind & 1u) != 0u ? fr.world[kind >> 1].y : fr.world[kind >> 1].x, apart = fr.world[kind >> 1].z;
    float deep = max(length(h), 1e-4), usual, missing = missingHeat(kind, w, deep / edge, usual);
    float hotter = (unpackHalf2x16(p.attr.x).x * 1000.0 + missing) / usual;
    bool drawn = drawnOut(kind >> 1);
    sound = (1.0 - holdsUntil(kind >> 1, hotter)) * condensedShare(lowerHalf(p.attr.y)) * (drawn ? 1.0 : smoothstep(0.12, 0.30, wholeShare(f)));
    if (sound <= 0.0) return false;
    float closed, over;
    strayed(kind, p.posH.xyz, h, closed, over);
    there = 1.0 - smoothstep(1.4, 3.5, over / apart / (1.0 + 0.4 * (edge - deep) / apart));
    sound *= there;
    return (drawn ? there : sound) > 0.98 && closed > 0.72;
}
bool underSkin(uint i, RenderParticle p, out float sound) {
    float there;
    return underSkin(i, p, sound, there);
}

// Where a place near the skin belongs on the planet as it was built.
vec3 homeAt(uint kind, vec3 p) {
    uint f = fitOf(kind);
    vec3 h = turnedBack(f, p - fit[f].xyz);
    for (int k = 0; k < 3; ++k) {
        float closed, over;
        vec3 off = strayed(kind, p, h, closed, over);
        h += turnedBack(f, off) * smoothstep(0.2, 0.6, closed);
    }
    return h;
}

// Whether the eye has come down to Earth that far, in radii above the round planet. `eye`: where it is on that one.
bool downTo(float height, out vec3 eye) {
    eye = homeAt(0u, fr.camPos.xyz);
    return grounded() && length(eye) < fr.world[0].x * (1.0 + height);
}


// How the skin lies around a knot: turns slopes at home into slopes here. `n`: straight out, `whole`: how much of it is.
mat3 lieOf(uint kind, uint k, out vec3 n, out float whole) {
    float edge = (kind & 1u) != 0u ? fr.world[kind >> 1].y : fr.world[kind >> 1].x;
    uint o = k * NET_WORDS;
    uvec4 around = fr.net[kind].x + uvec4(net[o + 4u], net[o + 5u], net[o + 6u], net[o + 7u]);
    vec3 way = homeWay(k), out_ = normalize(squareTo(fitOf(kind), way));
    // Two ways along the net, at home and here, and the one straight out.
    vec3 h1 = (homeWay(around.x) - homeWay(around.z)) * edge, h2 = (homeWay(around.y) - homeWay(around.w)) * edge;
    vec3 t1 = knot[around.x].at.xyz - knot[around.z].at.xyz, t2 = knot[around.y].at.xyz - knot[around.w].at.xyz;
    n = cross(t1, t2);
    float area = length(n), was = length(cross(h1, h2));
    n = area > 0.05 * was ? n / area : out_;
    whole = knot[k].at.w * smoothstep(0.1, 0.3, area / was) * (drawnOut(kind >> 1) ? 1.0 : smoothstep(0.0, 0.3, dot(n, out_)));
    float size = dot(t1, cross(t2, n));
    if (abs(size) < 1e-9) {
        whole = 0.0;
        return mat3(0.0);
    }
    return outerProduct(cross(t2, n) / size, h1) + outerProduct(cross(n, t1) / size, h2) + outerProduct(cross(t1, t2) / size, way);
}

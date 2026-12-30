// Packing and size of a published particle.
#ifndef THEIA_PARTICLE_GLSL
#define THEIA_PARTICLE_GLSL
#include "render_common.glsl"

// The float in the lower half of a word whose upper half holds something else.
float lowerHalf(uint w) { return unpackHalf2x16(w & 0xFFFFu).x; }

vec2 octEncodeN(vec3 n) {
    float s = abs(n.x) + abs(n.y) + abs(n.z);
    if (s < 1e-9) return vec2(0.0);
    n /= s;
    return n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
}
vec3 octDecodeN(vec2 e) {
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}

// Which way the gas of a star goes, in attr.y: 15 bits each, and the lowest one says that a black hole has swallowed it.
const uint GONE = 1u;
uint packWay(vec3 v) {
    uvec2 e = uvec2(round((octEncodeN(v) * 0.5 + 0.5) * 32767.0));
    return (e.x << 1) | (e.y << 16);
}
vec3 wayOf(RenderParticle p) { return octDecodeN(vec2((p.attr.y >> 1) & 32767u, (p.attr.y >> 16) & 32767u) / 32767.0 * 2.0 - 1.0); }

const uint UNDER_SEA = 1u << 15;  // in attr.z: the net over a sea of lava already shows this particle, but for the share in the
                                      // top byte (of a cloud, instead of the crust), see sea_cover.comp

// All stars have the same grain and spots. Each has them turned a way of its own, or some in a scene would look alike.
vec3 ownWay(uint star, vec3 home) {
    if ((star & 1u) != 0u) home = -home.zxy;
    if ((star & 2u) != 0u) home = home.yzx;
    if ((star & 4u) != 0u) home.xy = -home.xy;
    return home;
}

const float CALM_LEAST = 0.2;  // how whole a star has to be, or how far a particle has to belong to that, to count as such

// 1 inside a body, 0 for matter too thin to act as a fluid.
float condensedShare(float rho) { return smoothstep(0.03, 0.11, rho); }

// Cut open: how far a point lies above the plane through Earth's center that the planets move in.
bool cutOpen() { return (fr.mode.y & LOOK_CUT) != 0u; }
float aboveCut(vec3 p) { return p.z - fr.planet.z; }
// Whether a ball of this radius is part of the face of a cut.
bool onCut(vec3 p, float r) { return cutOpen() && aboveCut(p) > -2.2 * r; }
const float CELL_REACH = 2.0;  // of the piece of that face which is nearest to such a ball, in its radii

bool grounded() { return fr.groundLook.y > 0.0; }
// Shocks, or rock that falls back, are in a picture of their own.
bool frontsDrawn() { return fr.shock.y > 0.0 || fr.rain.x > 0.0; }
float nightLight() { return 1.0 - 0.7 * fr.rain.z; }  // what is left of the light that comes from everywhere
// On the ground the balls of a body lie flat in its surface, `flat_` times thinner than wide, and a little wider.
float plateSize(float r, float flat_) { return r * mix(1.0, 1.2, min(flat_ - 1.0, 1.0)); }

// Neighboring ids sit side by side in a planet, so they need a well-mixed hash.
uint hashId(uint x) {
    x = (x ^ (x >> 16)) * 0x7FEB352Du;
    x = (x ^ (x >> 15)) * 0x846CA68Bu;
    return x ^ (x >> 16);
}

// Radius of the ball a particle condenses to. The factor closes the gaps between packed neighbors.
float ballRadius(float rho, bool iron) {
    return 1.4 * pow(fr.replay.z / (4.189 * max(rho, iron ? 0.338 : 0.152)), 1.0 / 3.0);
}

// Plain crust in the sun. The liquid skin lights the darkest slab as a whole (composite.frag), and what a ball is
// brighter than that comes along with its glow (ball.frag). Rock and iron have the same green: a ball reads
// its own brightness from it.
const float CRUST_GREEN = 0.075, CRUST_DARKEST = 0.32;
vec3 crustColor(bool iron) { return iron ? vec3(0.050, CRUST_GREEN, 0.090) : vec3(0.105, CRUST_GREEN, 0.058); }
#endif

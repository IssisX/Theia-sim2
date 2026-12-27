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

// 1 inside a body, 0 for matter too thin to act as a fluid.
float condensedShare(float rho) { return smoothstep(0.03, 0.11, rho); }

// Cut open: how far a point lies above the plane through Earth's center that the planets move in.
bool cutOpen() { return (fr.mode.y & LOOK_CUT) != 0u; }
float aboveCut(vec3 p) { return p.z - fr.planet.z; }

bool grounded() { return fr.groundLook.y > 0.0; }
// On the ground the balls of a body lie flat in its surface, `flat_` times thinner than wide, and a little wider.
float plateSize(float r, float flat_) { return r * mix(1.0, 1.2, min(flat_ - 1.0, 1.0)); }

// Radius of the ball a particle condenses to. The factor closes the gaps between packed neighbors.
float ballRadius(float rho, bool iron) {
    return 1.4 * pow(fr.replay.z / (4.189 * max(rho, iron ? 0.338 : 0.152)), 1.0 / 3.0);
}
#endif

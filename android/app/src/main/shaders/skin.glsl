// The liquid skin closes the balls into one surface. At every pixel a small plane is fitted to the balls
// around it, one direction after the other: skin_across.frag, then skin_down.frag. A plane, because plain
// averaging would sink the surface wherever it is seen at a slant.
//
// Shape: view depth relative to Earth's, the depth's slope to the right and up, and the share of the
// surroundings that is covered. All of it and the glow are multiplied by that share, so that they
// blend correctly at edges.
#include "particle.glsl"
layout(set = 1, binding = 0) uniform sampler2D shapeTex;
layout(set = 1, binding = 1) uniform sampler2D glowTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outShape;
layout(location = 1) out vec4 outGlow;

const int TAPS = 12;             // to either side, between two and five per ball radius
const float DEPTH_REACH = 3.0;   // in skin radii: what lies farther in front or behind is another body

float skinRadius() { return 2.6 * ballRadius(0.0, false); }
float skinBase() { return dot(fr.planet.xyz - fr.camPos.xyz, fr.camForward.xyz); }

// Skin radius in units of the picture's height at a view depth.
float skinReach(float z) { return min(0.5 * skinRadius() * fr.camPos.w / z, 0.2); }

// Where nothing covers the pixel itself: the depth of what is around it, the nearer the more it counts.
// Taking simply the nearest would make neighboring rows jump between two bodies.
struct Around { float weight, depth; };
void look(inout Around a, float w, float z) {  // z relative to Earth's
    w *= exp(-clamp(z / skinRadius(), -40.0, 40.0));
    a.weight += w;
    a.depth += w * z;
}
const int LOOKS = 4;  // to either side

struct Fit { float s0, s1, s2, t0, t1; };
void add(inout Fit f, float w, float x, float z) {
    f.s0 += w; f.s1 += w * x; f.s2 += w * x * x;
    f.t0 += w * z; f.t1 += w * x * z;
}
// Depth in the middle and slope. A slope that few points support is drawn toward zero.
vec2 solve(Fit f) {
    float mx = f.s1 / f.s0, mz = f.t0 / f.s0;
    float slope = (f.t1 / f.s0 - mx * mz) / (f.s2 / f.s0 - mx * mx + 0.004);
    slope = clamp(slope, -6.0, 6.0);  // per skin radius
    return vec2(mz - slope * mx, slope);
}
float tapWeight(float t) { float k = 1.0 - t * t; return k * k; }
// Fades out what lies in front or behind. A sharp limit would draw streaks where it falls between two balls.
float depthWeight(float dz) { float q = dz / (DEPTH_REACH * skinRadius()); return tapWeight(min(abs(q), 1.0)); }

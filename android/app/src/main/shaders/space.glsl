// A scene with stars is drawn thing by thing, the nearest first and each behind what is already there (Blend::Behind), into one
// picture: light, and how much of what is behind it that hides. Each thing has a small program that runs only where it may be seen,
// see Space::drawNear(). The sky comes last, see last.glsl. A single program for all of it kept so much at hand for every dot that a
// phone's chip took 60 ms for a picture.
#include "particle.glsl"
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };
#include "look.glsl"
layout(set = 1, binding = 0) uniform sampler2D gasTex;     // light of the gas and how opaque it is
layout(set = 1, binding = 1) uniform sampler2D depthTex;   // how far away it is, by that
layout(set = 1, binding = 2) uniform sampler2D homeTex;    // where in its star it was at first, by that
layout(set = 1, binding = 6) uniform sampler3D grainTex;   // see space_grain.comp
layout(push_constant) uniform Push {
    vec2 texel;           // one dot of the picture
    float from, to;       // black holes part it into layers: how far in front of the eye this one begins and ends
    float after, until;   // and planets part that: which stars belong to this step
    uint which;           // FIRST: only where there is gas behind it, which is drawn after it. For a black hole: which one
} pc;
const uint FIRST = 1u;

// The place of a dot, 0 to 1, and from the middle of the picture as viewRay() has it.
vec2 placeOf(vec2 pixel) { return pixel * pc.texel; }
vec2 fromMiddle(vec2 uv) { return uv * 2.0 - 1.0 - vec2(fr.camUp.w, fr.camForward.w); }
// The angle between two dots.
float dotAngle() { return 2.0 * pc.texel.y / fr.camPos.w; }

// How opaque the gas of this layer is at a dot, and how far away. x = 0: there is none.
vec2 gasHere(vec2 uv) {
    float a = textureLod(gasTex, uv, 0.0).a, z = a > 1e-3 ? textureLod(depthTex, uv, 0.0).r / a : 1e6;
    return vec2(a >= 0.002 && z > pc.from && z <= pc.to ? a : 0.0, z);
}

// `lod`: log2 of how far apart two dots of the picture are there.
vec4 grain(vec3 p, float lod, float often) { return textureLod(grainTex, p * often, lod + log2(often * float(SPACE_GRAIN))); }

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
layout(set = 1, binding = 12) uniform sampler2D sparkTex;  // gas that is seen as single sparks, see spark.frag
layout(set = 1, binding = 13) uniform sampler2D sparkDepthTex;
layout(push_constant) uniform Push {
    vec2 texel;           // one dot of the picture
    float from, to;       // black holes part it into layers: how far in front of the eye this one begins and ends
    float after, until;   // and planets part that: which stars belong to this step
    uint which;           // FIRST: only where there is gas behind it, which is drawn after it. For a black hole: which one
} pc;
const uint FIRST = 1u;

// The place of a dot, 0 to 1.
vec2 placeOf(vec2 pixel) { return pixel * pc.texel; }
// The angle between two dots.
float dotAngle() { return 2.0 * pc.texel.y / fr.camPos.w; }

// How much of a dot a spark covers, and how far away that is.
vec2 sparkAt(vec2 uv) {
    float a = textureLod(sparkTex, uv, 0.0).a;
    return vec2(a, a > 1e-3 ? textureLod(sparkDepthTex, uv, 0.0).r / a : 1e6);
}
// How opaque the gas is at a dot, and how far away. A spark before it hides what is behind as well.
vec2 gasAt(vec2 uv) {
    float a = textureLod(gasTex, uv, 0.0).a;
    vec2 soft = vec2(a, a > 1e-3 ? textureLod(depthTex, uv, 0.0).r / a : 1e6), spark = sparkAt(uv);
    return spark.x > 0.5 && spark.y < soft.y ? vec2(1.0 - (1.0 - spark.x) * (1.0 - soft.x), spark.y) : soft;
}
// The same of that of this layer. x = 0: there is none.
vec2 gasHere(vec2 uv) {
    vec2 gas = gasAt(uv);
    return vec2(gas.x >= 0.002 && gas.y > pc.from && gas.y <= pc.to ? gas.x : 0.0, gas.y);
}

// `lod`: log2 of how far apart two dots of the picture are there.
vec4 grain(vec3 p, float lod, float often) { return textureLod(grainTex, p * often, lod + log2(often * float(SPACE_GRAIN))); }
// Where a curtain of gas stands on a star, up to 1: a dark ribbon before its bright surface (star.glsl), a flame before the sky (flames.glsl).
float curtainAt(vec3 out_, float lod) {
    vec4 one = grain(out_, lod, 0.43), two = grain(out_.yzx, lod, 0.61);
    return (1.0 - smoothstep(0.0, 0.055, abs(one.b - 0.5))) * smoothstep(0.50, 0.58, two.b);
}
// Whether light comes from a star like the Sun, 0, or from one so hot that it is blue, 1.
float hotness(vec3 light) { return smoothstep(0.35, 0.95, light.b / max(light.r, 1e-3)); }

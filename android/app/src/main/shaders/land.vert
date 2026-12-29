#version 460
// The land around an eye that stands on Earth. Mountains can be higher than the eye, so land.frag follows every ray from
// the eye itself down to the ground, up to where it gets below the deepest canyon or out again above the highest peak.
// Those are the two skins that are drawn here: the low one from above, the high one from inside.
#include "particle.glsl"
#include "world.glsl"
#include "relief.glsl"
#define NET_BINDING 9
#define KNOT_BINDING 10
#define CORNER_BINDING 11
#include "net.glsl"

layout(location = 0) out vec3 vHome;       // where on the round planet this is
layout(location = 1) flat out vec3 vEye;   // and the eye
layout(location = 2) out vec4 vWay;        // from the eye to here; Kelvin as a share of what it was
layout(location = 3) out mat3 vOut;        // from slopes at home to slopes here
layout(location = 6) flat out uint vHigh;

void main() {
    bool high = gl_InstanceIndex == 1;
    uint k = uint(gl_VertexIndex), f = fitOf(0u);
    float edge = fr.world[0].x, size = edge * (1.0 + (high ? RELIEF_HIGH : LAND_LOW)), whole;
    vec3 way = homeWay(k), n;
    mat3 lie = lieOf(0u, k, n, whole);
    // Where the skin is torn it says nothing, but the land on this side of the hole still has to be found.
    float sound = smoothstep(0.3, 0.7, whole);
    vec3 calm = fit[f].xyz + turnedBy(f, way * size), at = mix(calm, knot[k].at.xyz + n * (size - edge), sound);
    vHome = way * size;
    bool here = downTo(AMONG_PEAKS, vEye);
    vWay = vec4(at - fr.camPos.xyz, knot[k].heat.y);
    vOut = sound > 0.5 ? lie : mat3(fit[f + 4u].xyz, fit[f + 5u].xyz, fit[f + 6u].xyz);
    vHigh = high ? 1u : 0u;
    gl_Position = here && wholeShare(f) > 0.1 ? fr.viewProj * vec4(at, 1.0) : vec4(0.0, 0.0, -1.0, 1.0);
}

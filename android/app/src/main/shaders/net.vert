#version 460
// The skin over a planet: one closed net at the height of the highest mountain. net.frag looks from there for the ground
// below. The net may be bent in any way, so every knot says how a ray and a slope there look at home, on the round planet.
#include "particle.glsl"
#include "world.glsl"
#include "relief.glsl"
#define NET_BINDING 9
#define KNOT_BINDING 10
#define CORNER_BINDING 11
#include "net.glsl"

layout(location = 0) out vec3 vHome;       // where on the round planet this is
layout(location = 1) out vec4 vWay;        // the way that the ray has come from the eye; how far away the eye is along its axis
layout(location = 2) out mat3 vOut;        // from slopes at home to slopes here
layout(location = 5) out vec4 vHeat;       // as in NetKnot
layout(location = 6) out vec4 vLight;
layout(location = 7) out vec4 vPlace;      // on the ground right below, and how much of the skin is whole
layout(location = 8) flat out uint vPart;

void main() {
    uint part_ = uint(gl_InstanceIndex), k = uint(gl_VertexIndex);
    float edge = (part_ & 1u) != 0u ? fr.world[part_ >> 1].y : fr.world[part_ >> 1].x, whole;
    vec3 way = homeWay(k), n;
    NetKnot me = knot[k];
    vOut = lieOf(part_, k, n, whole);

    vec3 at = me.at.xyz + n * (RELIEF_HIGH * edge);
    vHome = way * (edge * (1.0 + RELIEF_HIGH));
    vWay = vec4((at - fr.camPos.xyz) * vOut, dot(at - fr.camPos.xyz, fr.camForward.xyz));
    vHeat = me.heat;
    vLight = me.light;
    vPlace = vec4(me.at.xyz, whole);
    vPart = part_;
    vec3 eye;
    gl_Position = part_ == 0u && downTo(AMONG_PEAKS, eye) ? vec4(0.0, 0.0, -1.0, 1.0) : fr.viewProj * vec4(at, 1.0);
}

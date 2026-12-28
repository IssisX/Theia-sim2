#version 460
// The skin over a planet: one closed net at the height of the highest mountain. net.frag looks from there for the ground
// below. The net may be bent in any way, so every knot says how a ray and a slope there look at home, on the round planet.
#include "particle.glsl"
#include "world.glsl"
#include "relief.glsl"
layout(std430, set = 0, binding = 9) readonly buffer NetBlock { uint net[]; };
layout(std430, set = 0, binding = 10) readonly buffer KnotBlock { NetKnot knot[]; };

layout(location = 0) out vec3 vHome;       // where on the round planet this is
layout(location = 1) out vec4 vWay;        // the way that the ray has come from the eye; how far away the eye is along its axis
layout(location = 2) out mat3 vOut;        // from slopes at home to slopes here
layout(location = 5) out vec4 vHeat;       // as in NetKnot
layout(location = 6) out vec4 vLight;
layout(location = 7) out vec4 vPlace;      // on the ground right below, and how much of the skin is whole
layout(location = 8) flat out uint vPart;

vec3 homeWay(uint k) { uint o = k * NET_WORDS; return uintBitsToFloat(uvec3(net[o], net[o + 1u], net[o + 2u])); }

void main() {
    uint part_ = uint(gl_InstanceIndex), k = uint(gl_VertexIndex), first = fr.net[part_].x, o = k * NET_WORDS, f = part_ * FIT_VECS;
    float edge = (part_ & 1u) != 0u ? fr.world[part_ >> 1].y : fr.world[part_ >> 1].x;
    uvec4 around = first + uvec4(net[o + 4u], net[o + 5u], net[o + 6u], net[o + 7u]);
    vec3 way = homeWay(k), out_ = normalize(squareTo(f, way));
    NetKnot me = knot[k];

    // Two ways along the net, at home and here, and the one straight out.
    vec3 h1 = (homeWay(around.x) - homeWay(around.z)) * edge, h2 = (homeWay(around.y) - homeWay(around.w)) * edge;
    vec3 t1 = knot[around.x].at.xyz - knot[around.z].at.xyz, t2 = knot[around.y].at.xyz - knot[around.w].at.xyz;
    vec3 n = cross(t1, t2);
    float area = length(n), was = length(cross(h1, h2));
    n = area > 0.05 * was ? n / area : out_;
    float whole = me.at.w * smoothstep(0.1, 0.3, area / was) * smoothstep(0.0, 0.3, dot(n, out_));
    float size = dot(t1, cross(t2, n));
    vec3 r1 = cross(t2, n) / size, r2 = cross(n, t1) / size, r3 = cross(t1, t2) / size;
    if (abs(size) < 1e-9) {
        r1 = r2 = r3 = vec3(0.0);
        whole = 0.0;
    }
    vOut = outerProduct(r1, h1) + outerProduct(r2, h2) + outerProduct(r3, way);

    vec3 at = me.at.xyz + n * (RELIEF_HIGH * edge);
    vHome = way * (edge * (1.0 + RELIEF_HIGH));
    vWay = vec4((at - fr.camPos.xyz) * vOut, dot(at - fr.camPos.xyz, fr.camForward.xyz));
    vHeat = me.heat;
    vLight = me.light;
    vPlace = vec4(me.at.xyz, whole);
    vPart = part_;
    gl_Position = fr.viewProj * vec4(at, 1.0);
}

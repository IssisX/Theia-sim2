#version 460
// Gas of stars. Each particle becomes a camera-facing quad that carries its SPH kernel, as in splat.vert, but all of it only
// glows, and black holes bend its light.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 2) readonly buffer OrderBlock { uint order[]; };
layout(std430, set = 0, binding = 7) readonly buffer HomeBlock { uint home[]; };
#include "fit.glsl"
#include "gas.glsl"
layout(std430, set = 0, binding = 4) readonly buffer SplatBlock { Splat splat[]; };
layout(push_constant) uniform Pass {
    vec4 place;   // where on its target the picture goes: how large, and where its middle is
    uint before;  // see gas_wide.frag
} pc;

layout(location = 0) out vec2 vUv;
layout(location = 1) flat out vec4 vGlow;    // light, optical depth through the center. Of a star that is whole: light at the rim
layout(location = 2) flat out vec4 vHome;    // where in its star it was at first, in radii of that, and view depth
layout(location = 3) out vec2 vShade;        // from the middle of a black hole's shadow, in radii of that
layout(location = 4) flat out vec4 vMore;    // how much more light that is in the middle of its disc, and see behindStar()
layout(location = 5) out vec4 vRay;          // see lookPast()
layout(location = 6) flat out vec4 vRim;     // see discOf(), and how green and blue fall off toward its rim
layout(location = 7) flat out vec4 vCalm;    // how far this gas ends at its rim, how large it is, the bit of that star, see gas_where.frag, and
                                             // how far that shows its outside there

void main() {
    uint id = order[uint(gl_VertexIndex) >> 2];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    RenderParticle p = part[id];
    Splat s = splat[id];
    float z = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz), size = abs(s.size);
    vec2 calm = unpackUnorm2x16(s.calm), off = s.arms.xy * corner.x + s.arms.zw * corner.y;
    uint star = (p.attr.z >> 1) & 7u, o = star * STAR_VECS;
    vec3 first = vec3(unpackSnorm2x16(home[2u * id]), unpackSnorm2x16(home[2u * id + 1u] & 0xFFFFu).x) * HOME_REACH;
    vUv = corner * quadReach(s.tau);
    vGlow = vec4(s.light, s.tau);
    vHome = vec4(ownWay(star, first), z);
    vShade = s.shade + off * s.shadeOf;
    vMore = vec4(vec3(0.0), behindStar(z));
    vRay = vec4(0.0, 0.0, 1.0, 0.0);
    vRim = vec4(0.0);
    // While a star is torn or melts into another one its gas goes on beyond a rim that is no more.
    vCalm = vec4(smoothstep(0.5, 1.0, calm.x), size, fit[o + 11u].z, calm.x * calm.y);
    if (calm.x > 0.0) {
        float hot = fr.mode.x == VIEW_THERMAL ? clamp(1.7 * s.light.b / max(s.light.r, 1e-6) - 0.6, 0.0, 1.0) : 1.0;  // colors that stand for something keep their hue
        vMore.rgb = s.light * mix(vec3(0.84, 0.95, 0.99), vec3(0.85), hot) * (calm.x * calm.y);
        vGlow.rgb -= vMore.rgb;
        Aside a = asideOf(o, star, p);
        vRay = lookPast(a, o, p.posH.xyz, (fr.camRight.xyz * vUv.x + fr.camUp.xyz * vUv.y) * size);
        vRim = vec4(discOf(a, o, dotAt(z)), mix(vec2(0.75, 1.25), vec2(0.5), hot));
        vMore.rgb *= pow(vec3(a.flat_), vec3(0.5, vRim.zw));
    }
    gl_Position = fr.viewProj * vec4(s.at + fr.camRight.xyz * off.x + fr.camUp.xyz * off.y, 1.0);
    gl_Position.xy = gl_Position.xy * pc.place.xy + gl_Position.w * pc.place.zw;
    gl_Position.z = nearness(z) * gl_Position.w;  // for what is hidden, see gas_core.vert
}

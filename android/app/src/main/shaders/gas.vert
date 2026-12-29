#version 460
// Gas of stars. Each particle becomes a camera-facing quad that carries its SPH kernel, as in splat.vert, but all of it only
// glows, and black holes bend its light.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 2) readonly buffer OrderBlock { uint order[]; };
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };
layout(std430, set = 0, binding = 7) readonly buffer HomeBlock { uint home[]; };
#include "look.glsl"
#include "lens.glsl"
#include "fit.glsl"

layout(location = 0) out vec2 vUv;
layout(location = 1) flat out vec4 vGlow;    // light, optical depth through the center. Of a star that is whole: light at the rim
layout(location = 2) flat out vec4 vHome;    // where in its star it was at first, in radii of that, and view depth
layout(location = 3) out vec2 vShade;        // from the middle of a black hole's shadow, in radii of that
layout(location = 4) flat out vec3 vMore;    // how much more light that is in the middle of its disc
layout(location = 5) out vec4 vRay;          // which way one looks past its middle, as if it was still round: aside, aside, on.
                                             // How far above the plane of a cut one is there
layout(location = 6) flat out vec4 vRim;     // how far away it is, squared, in radii of its disc, how sharp that ends, how green
                                             // and blue fall off toward its rim
layout(location = 7) flat out float vCalm;   // how far this gas belongs to it

void main() {
    uint id = order[uint(gl_VertexIndex) >> 2];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    RenderParticle p = part[id];
    float z = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz), h = p.posH.w;
    vUv = corner;
    vGlow = vHome = vec4(0.0);
    vShade = vec2(1e4);
    vMore = vec3(0.0);
    vRay = vec4(0.0, 0.0, 1.0, 0.0);
    vRim = vec4(0.0);
    vCalm = 0.0;

    // Deep inside a star a fixed few stand for all others, or most of the work would go to what nobody sees.
    float surface = float((p.attr.z >> 16) & 255u) / 255.0;
    float keep = mix(fr.quality.x, 1.0, smoothstep(0.02, 0.10, surface));
    float over = cutOpen() ? aboveCut(p.posH.xyz) / h : 0.0;  // above the plane of a cut
    if (z < fr.range.x || over > 1.5 || float(hashId(id) >> 24) >= keep * 256.0) {
        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
        return;
    }

    vec2 seen = unpackHalf2x16(p.attr.x);  // thousand kelvin, speed
    vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w)), rel = p.posH.xyz - fr.camPos.xyz;
    float facing = clamp(-dot(n, normalize(rel)), 0.0, 1.0), edge = smoothstep(0.10, 0.40, surface);
    uvec2 was = uvec2(home[2u * id], home[2u * id + 1u]);
    vec3 first = vec3(unpackSnorm2x16(was.x), unpackSnorm2x16(was.y & 0xFFFFu).x) * HOME_REACH;
    uint star = (p.attr.z >> 1) & 7u, o = star * STAR_VECS;
    // Whether it still lies where it belongs in a star that is whole, and not farther out.
    vec3 now = toHome(o, p.posH.xyz - fit[o].xyz);
    float calm = fr.mode.x == VIEW_THERMAL ? fit[o].w * (1.0 - smoothstep(0.28, 0.50, length(now - first))) * (1.0 - smoothstep(0.03, 0.12, length(now) - length(first))) : 0.0;
    // At the outside of a star that is whole the gas just above a cut stays, or the edge of that had dents where gas is sparse.
    // It ends at that edge, see gas.frag.
    float left = over > 0.0 ? calm * edge * (1.0 - smoothstep(0.5, 1.5, over)) : 1.0;
    if (over > 0.0) calm = 1.0;
    if (onCut(p.posH.xyz, h)) edge = 0.0;  // one looks at it from above, wherever it thins out
    vec3 light;
    float clear = 1.0;
    if (fr.mode.x == VIEW_MATERIAL) {
        light = fr.materialColor[p.attr.z & 15u].rgb * mix(1.2, 0.35 + 1.1 * facing, edge);
    } else if (fr.mode.x == VIEW_VELOCITY) {
        light = sampleRamp(RAMP_VELOCITY, seen.y / fr.gas.z).rgb * mix(1.0, 0.5 + 0.6 * facing, edge);
    } else {
        // Gas that has cooled down catches its electrons again and lets light through, and glows rose while it does.
        float hot = seen.x * 1000.0, cold = 1.0 - smoothstep(1500.0, 4600.0, hot);
        vec4 g = sampleRamp(RAMP_GAS, log(max(hot, 2600.0) / GAS_DULL) / (GAS_DECADES * 2.302585));
        g = mix(g, vec4(1.0, 0.23, 0.13, 0.50), cold);
        clear = mix(0.22, 1.0, smoothstep(600.0, 3600.0, hot));
        // Near the rim one looks through less of the gas, into cooler gas that lies higher. Where the rim of a star is that is
        // whole gas.frag knows better.
        light = g.rgb * g.w * mix(vec3(1.0), vec3(0.16, 0.07, 0.03) + vec3(0.98, 1.10, 1.17) * pow(vec3(mix(facing, 1.0, calm)), vec3(0.45, 0.75, 1.10)), edge);
    }
    uint clump = (p.attr.z >> 8) & 31u;
    if ((p.attr.z & (1u << 13)) != 0u && (fr.mode.y & OVERLAY_ESCAPE) != 0u) light = light * 0.5 + vec3(0.10, 0.42, 0.62);
    if (fr.mode.w != 0u && clump == fr.mode.w) light = light * 1.25 + vec3(0.03, 0.05, 0.05);

    float radius = 2.0 * h, tau = fr.gas.y * fr.replay.z / (h * h);
    // Below a pixel it keeps its light by growing to one and thinning out.
    float pixel = z * 2.0 / (fr.camPos.w * fr.target.y), grown = max(radius, 1.1 * pixel);
    tau *= left * clear * (radius * radius) / (grown * grown) / keep;
    // The fragment stage takes SPLAT_CUTOFF off the opacity, and the quad ends exactly where nothing is left. Without that each
    // particle would end in a small step, and where hundreds lie over each other those add up to static. It is so much thicker
    // that it gives as much light as without that. What would hardly be seen is left out.
    float thick = tau / SPLAT_CUTOFF, more = max(thick, 1.0);
    for (int i = 0; i < 3; ++i) more = max(thick + clamp(thick - 1.0, 0.0, 1.0) * (7.0 - 6.0 * pow(more, -1.0 / 6.0)), 1.0);
    tau = more * SPLAT_CUTOFF;
    vUv = corner * sqrt(max(1.0 - pow(more, -1.0 / 6.0), 0.0));

    mat2 drawn;
    vec2 shade;
    float shadeOf;
    vec3 at = seenAt(p.posH.xyz, drawn, shade, shadeOf);
    vec2 off = drawn * vUv * grown;
    vShade = shade + off * shadeOf;
    vGlow = vec4(light, tau);
    vHome = vec4(ownWay(star, first), z);
    if (calm > 0.0) {
        vec3 beside = (fr.camRight.xyz * vUv.x + fr.camUp.xyz * vUv.y) * grown;
        vec3 eye = toHome(o, fr.camPos.xyz - fit[o].xyz), on = -normalize(eye);
        vec3 one = normalize(abs(on.z) < 0.7 ? vec3(on.y, -on.x, 0.0) : vec3(0.0, on.z, -on.y));
        vec3 ray = toHome(o, rel + beside) / length(eye);
        vRay = vec4(dot(ray, one), dot(ray, cross(on, one)), dot(ray, on), aboveCut(p.posH.xyz + beside));
        float rim = fr.starLook[star].z, hot = clamp(1.7 * light.b / max(light.r, 1e-6) - 0.6, 0.0, 1.0);
        vMore = light * mix(vec3(0.84, 0.95, 0.99), vec3(0.85), hot) * (calm * edge);
        vGlow.rgb -= vMore;
        vRim = vec4(dot(eye, eye) / (rim * rim), 3.6 * rim / (pixel * fit[o + 1u].w), mix(vec2(0.75, 1.25), vec2(0.5), hot));
        vCalm = calm;
    }
    gl_Position = fr.viewProj * vec4(at + fr.camRight.xyz * off.x + fr.camUp.xyz * off.y, 1.0);
}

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

layout(location = 0) out vec2 vUv;
layout(location = 1) flat out vec4 vGlow;    // light, optical depth through the center
layout(location = 2) flat out vec4 vHome;    // where in its star it was at first, in radii of that, and view depth
layout(location = 3) out vec2 vShade;        // from the middle of a black hole's shadow, in radii of that

void main() {
    uint id = order[uint(gl_VertexIndex) >> 2];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    RenderParticle p = part[id];
    float z = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz), h = p.posH.w;
    vUv = corner;
    vGlow = vHome = vec4(0.0);
    vShade = vec2(1e4);

    // Deep inside a star a fixed few stand for all others, or most of the work would go to what nobody sees.
    float surface = float((p.attr.z >> 16) & 255u) / 255.0;
    float keep = mix(fr.quality.x, 1.0, smoothstep(0.02, 0.10, surface));
    if (z < fr.range.x || (cutOpen() && aboveCut(p.posH.xyz) > 0.0) || float(hashId(id) >> 24) >= keep * 256.0) {
        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
        return;
    }

    vec2 seen = unpackHalf2x16(p.attr.x);  // thousand kelvin, speed
    vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w)), rel = p.posH.xyz - fr.camPos.xyz;
    float facing = clamp(-dot(n, normalize(rel)), 0.0, 1.0), edge = smoothstep(0.10, 0.40, surface);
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
        // Near the rim one looks through less of the gas, into cooler gas that lies higher.
        light = g.rgb * g.w * mix(vec3(1.0), vec3(0.16, 0.07, 0.03) + vec3(0.98, 1.10, 1.17) * pow(vec3(facing), vec3(0.45, 0.75, 1.10)), edge);
    }
    uint clump = (p.attr.z >> 8) & 31u;
    if ((p.attr.z & (1u << 13)) != 0u && (fr.mode.y & OVERLAY_ESCAPE) != 0u) light = light * 0.5 + vec3(0.10, 0.42, 0.62);
    if (fr.mode.w != 0u && clump == fr.mode.w) light = light * 1.25 + vec3(0.03, 0.05, 0.05);

    float radius = 2.0 * h, tau = fr.gas.y * fr.replay.z / (h * h);
    // Below a pixel it keeps its light by growing to one and thinning out.
    float pixel = z * 2.0 / (fr.camPos.w * fr.target.y), grown = max(radius, 1.1 * pixel);
    tau *= clear * (radius * radius) / (grown * grown) / keep;
    // The fragment stage drops opacity below SPLAT_CUTOFF; end the quad exactly there.
    vUv = corner * sqrt(max(1.0 - pow(SPLAT_CUTOFF / max(tau, SPLAT_CUTOFF), 1.0 / 6.0), 0.0));

    mat2 drawn;
    vec2 shade;
    float shadeOf;
    vec3 at = seenAt(p.posH.xyz, drawn, shade, shadeOf);
    vec2 off = drawn * vUv * grown;
    vShade = shade + off * shadeOf;
    vGlow = vec4(light, tau);
    uvec2 was = uvec2(home[2u * id], home[2u * id + 1u]);
    vHome = vec4(unpackSnorm2x16(was.x), unpackSnorm2x16(was.y & 0xFFFFu).x, 0.0) * HOME_REACH;
    if ((p.attr.z & 2u) != 0u) vHome.xyz = -vHome.zxy;  // no two stars that meet look alike
    vHome.w = z;
    gl_Position = fr.viewProj * vec4(at + fr.camRight.xyz * off.x + fr.camUp.xyz * off.y, 1.0);
}

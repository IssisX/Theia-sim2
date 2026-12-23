#version 460
// Each particle becomes a camera-facing quad carrying its SPH kernel. The fragment stage turns
// kernel column density into opacity, so the sorted blend integrates emission and absorption
// through the body like a ray-marched volume.
#include "render_common.glsl"
layout(std430, set = 0, binding = 1) readonly buffer ParticleBlock { RenderParticle part[]; };
layout(std430, set = 0, binding = 2) readonly buffer OrderBlock { uint order[]; };
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };

layout(location = 0) out vec2 vUv;
layout(location = 1) flat out vec4 vEmission;   // rgb, optical depth through the center
layout(location = 2) flat out vec4 vAlbedo;     // ambient rgb, view depth
layout(location = 3) flat out vec4 vNormal;     // view-space normal, lighting weight

vec4 sampleRamp(int row, float x) {
    float f = clamp(x, 0.0, 1.0) * float(RAMP_SAMPLES - 1);
    int i = min(int(f), RAMP_SAMPLES - 2);
    return mix(ramp[row * RAMP_SAMPLES + i], ramp[row * RAMP_SAMPLES + i + 1], f - float(i));
}
vec3 octDecodeN(vec2 e) {
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}

void main() {
    uint id = order[uint(gl_VertexIndex) >> 2];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    RenderParticle p = part[id];
    vec3 rel = p.posH.xyz - fr.camPos.xyz;
    float z = dot(rel, fr.camForward.xyz);
    float h = p.posH.w;
    vUv = corner;
    vEmission = vAlbedo = vNormal = vec4(0.0);

    // Buried matter is seen only as a smooth glow, so a fixed subset of it can stand for the rest.
    // Without this, overdraw inside a planet grows with resolution and dominates the frame.
    float surface = float((p.attr.z >> 16) & 255u) / 255.0;
    vec2 b = unpackHalf2x16(p.attr.y);
    float condensed = smoothstep(0.03, 0.11, b.x);
    float keep = mix(1.0, fr.quality.x, condensed * (1.0 - smoothstep(0.02, 0.12, surface)));
    if (z < fr.range.x || float(p.attr.z >> 24) >= keep * 256.0) {
        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
        return;
    }

    vec2 a = unpackHalf2x16(p.attr.x);
    float tempK = a.x * 1000.0, speed = a.y, rho = b.x, heating = b.y;
    uint mat = p.attr.z & 15u, phase = (p.attr.z >> 4) & 15u, clump = (p.attr.z >> 8) & 31u;
    bool escaping = (p.attr.z & (1u << 13)) != 0u;
    bool iron = (mat & 1u) != 0u;
    float mass = fr.replay.z;

    // Column density through the kernel center: 0.557 m / h^2 for the Wendland C2 kernel.
    float column = 0.557 * mass / (h * h);
    vec3 emission = vec3(0.0), albedo = vec3(0.0);
    float kappa;
    uint mode = fr.mode.x;
    if (mode == VIEW_THERMAL) {
        vec4 bb = sampleRamp(iron ? RAMP_IRON : RAMP_BLACKBODY, tempK / RAMP_MAX_KELVIN);
        emission = bb.rgb * bb.w;
        if (iron) {
            // Shade the core as a body of its own so it reads as a sphere through the mantle.
            vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w));
            float edge = smoothstep(0.10, 0.35, surface);
            float nv = clamp(-dot(n, normalize(rel)), 0.0, 1.0);
            float nl = max(dot(n, fr.sun.xyz), 0.0);
            emission *= mix(1.2, 0.22 + 0.95 * nv * nv + 0.35 * nl, edge);
            emission += edge * pow(nv, 9.0) * vec3(0.55, 1.15, 1.30) * bb.w * 0.6;
        }
        albedo = vec3(0.0015);
        kappa = iron ? 42.0 : mix(24.0, 6.5, condensed);
        // Freshly shocked matter outshines its surroundings while the front passes.
        emission *= 1.0 + 1.5 * clamp(heating * 0.35, 0.0, 1.5);
    } else {
        vec3 c;
        if (mode == VIEW_VELOCITY) c = sampleRamp(RAMP_VELOCITY, speed / RAMP_MAX_SPEED).rgb;
        else if (mode == VIEW_MATERIAL) c = fr.materialColor[mat & 3u].rgb;
        else c = fr.phaseColor[min(phase, 4u)].rgb * (0.62 + 0.38 * smoothstep(300.0, 9000.0, tempK));
        // Layers and phases are drawn see-through; the gain gives back the brightness that costs.
        emission = c * (mode == VIEW_VELOCITY ? 1.0 : iron ? 1.6 : 1.45);
        albedo = vec3(0.0);
        // Speed is read off the surface; layers and phases are worth seeing through the mantle.
        kappa = iron ? 42.0 : mode == VIEW_VELOCITY ? 20.0 : mix(20.0, 3.5, condensed);
    }
    if (escaping && (fr.mode.y & OVERLAY_ESCAPE) != 0u) emission = emission * 0.5 + vec3(0.10, 0.42, 0.62);
    if (fr.mode.w != 0u && clump == fr.mode.w) emission = emission * 1.25 + vec3(0.03, 0.05, 0.05);

    // Loose rock and iron have too few neighbors to act as a fluid, and their kernels would smear
    // them over several Earth radii until nothing can be seen. Such a particle is drawn as the ball
    // it condenses to, with a soft edge, so no debris goes missing.
    float loose = (1.0 - smoothstep(0.01, 0.045, rho)) * (1.0 - smoothstep(3600.0, 5000.0, tempK));
    float radius = 2.0 * h, tau = kappa * column;
    if (loose > 0.0) {
        float ball = 1.4 * pow(mass / (4.189 * (iron ? 0.338 : 0.152)), 1.0 / 3.0);
        radius *= pow(ball / radius, loose);
        tau *= pow(4.0 / tau, loose);
        if (mode == VIEW_THERMAL) albedo = mix(albedo, vec3(0.034, 0.027, 0.023), loose);  // cold slag stays visible
    }

    // Sub-pixel particles keep their total light by growing to one pixel and thinning out.
    float pixel = z * 2.0 / (fr.camPos.w * fr.target.y);
    float grown = max(radius, 1.1 * pixel);
    tau *= (radius * radius) / (grown * grown);
    tau = max(tau, 0.02 * condensed) / keep;
    // The fragment stage drops opacity below SPLAT_CUTOFF; end the quad exactly there.
    float inner = sqrt(max(1.0 - pow(SPLAT_CUTOFF / tau, 1.0 / 6.0), 0.0));
    vUv = corner * inner;

    vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w));
    vNormal = vec4(vec3(dot(n, fr.camRight.xyz), dot(n, fr.camUp.xyz), -dot(n, fr.camForward.xyz)) * (1.0 - loose),
                   max(smoothstep(0.06, 0.3, surface) * condensed, loose));
    vEmission = vec4(emission, tau);
    vAlbedo = vec4(albedo, z);
    vec3 world = p.posH.xyz + (fr.camRight.xyz * vUv.x + fr.camUp.xyz * vUv.y) * grown;
    gl_Position = fr.viewProj * vec4(world, 1.0);
}

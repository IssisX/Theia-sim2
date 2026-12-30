#version 460
// Each particle becomes a camera-facing quad carrying its SPH kernel. The fragment stage turns
// kernel column density into opacity, so the sorted blend integrates emission and absorption
// through the body like a ray-marched volume.
#include "particle_color.glsl"
#include "front.glsl"
#include "shock.glsl"
#include "world.glsl"
#include "vapor.glsl"
#define NET_BINDING 9
#define KNOT_BINDING 10
#define CORNER_BINDING 11
#include "net.glsl"
layout(std430, set = 0, binding = 2) readonly buffer OrderBlock { uint order[]; };

layout(location = 0) out vec2 vUv;
layout(location = 1) flat out vec4 vEmission;   // rgb, optical depth through the center
layout(location = 2) flat out vec4 vAlbedo;     // ambient rgb, view depth
layout(location = 3) flat out vec4 vNormal;     // view-space normal, lighting weight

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
    Look l = unpackLook(p);
    float condensed = condensedShare(l.rho);
    float keep = mix(1.0, fr.quality.x, condensed * (1.0 - smoothstep(0.02, 0.12, l.surface)));
    bool gone = z < fr.range.x || (cutOpen() && aboveCut(p.posH.xyz) > 0.0) || float(hashId(id) >> 24) >= keep * 256.0;
    // Whole crust is no glow. It only becomes one when the planets themselves fade.
    float share = 1.0, sound;
    if (fr.vapor.x > 0.0) share -= vaporShare(l.rho, l.tempK) * vaporReach(p.posH.xyz - fr.planet.xyz);  // the cloud shows it
    gone = gone || share <= 0.0;
    if (!gone && (fr.mode.y & LOOK_WORLDS) != 0u && fr.quality.y < 1.0 &&
        ((p.attr.z & UNDER_SEA) != 0u || underSkin(id, p, sound))) {
        share *= smoothstep(0.5, 1.0, fr.quality.y);
        gone = share <= 0.0;
    }
    if (gone) {
        gl_Position = vec4(2.0, 2.0, 0.0, 1.0);
        return;
    }

    float mass = fr.replay.z;

    // Column density through the kernel center: 0.557 m / h^2 for the Wendland C2 kernel.
    float column = 0.557 * mass / (h * h);
    vec3 emission = vec3(0.0), albedo = vec3(0.0);
    float kappa = 0.0;
    uint mode = fr.mode.x;
    if (filmed()) {
        vec4 glow = thermalGlow(l);
        emission = glow.rgb * crustLight(l).x;
        if (l.iron) {
            // Shade the core as a body of its own so it reads as a sphere through the mantle.
            vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w));
            float edge = smoothstep(0.10, 0.35, l.surface);
            float nv = clamp(-dot(n, normalize(rel)), 0.0, 1.0);
            float nl = max(dot(n, fr.sun.xyz), 0.0);
            emission *= mix(1.2, 0.22 + 0.95 * nv * nv + 0.35 * nl, edge);
            emission += edge * pow(nv, 9.0) * vec3(0.55, 1.15, 1.30) * glow.w * 0.6;
        }
        albedo = vec3(0.0015);
        kappa = l.iron ? 42.0 : mix(24.0, 6.5, condensed);
        if (painted()) {
            vec3 paint = paintOf(p, l);
            dye(paint, albedo, emission);
            albedo += 0.05 * paint;
        }
        if (fr.shock.x > 0.0) emission += shockGlow(l);
    }
    if (mode != VIEW_THERMAL) {
        // Layers and phases are drawn see-through; the gain gives back the brightness that costs. Worlds of rock turn into that
        // where nothing is left of them but their glow.
        float data = painted() ? smoothstep(0.7, 1.0, fr.quality.y) : 1.0;
        emission = mix(emission, dataColor(p, l) * (mode == VIEW_VELOCITY ? 1.0 : l.iron ? 1.6 : 1.45), data);
        albedo *= 1.0 - data;
        // Speed is read off the surface; layers and phases are worth seeing through the mantle.
        kappa = mix(kappa, l.iron ? 42.0 : mode == VIEW_VELOCITY ? 20.0 : mix(20.0, 3.5, condensed), data);
    }
    emission = markColor(emission, l);

    // Loose rock and iron have too few neighbors to act as a fluid, and their kernels would smear
    // them over several Earth radii until nothing can be seen. Such a particle is drawn as the ball
    // it condenses to, with a soft edge, so no debris goes missing.
    float loose = (1.0 - smoothstep(0.01, 0.045, l.rho)) * (1.0 - smoothstep(3600.0, 5000.0, l.tempK));
    float radius = 2.0 * h, tau = kappa * column;
    if (loose > 0.0) {
        // The further it all dissolves, the wider and fainter, or drops would be the only hard things left.
        float wide = 1.0 + 3.0 * fr.quality.y * fr.quality.y, ball = ballRadius(0.0, l.iron) * wide;
        radius *= pow(ball / radius, loose);
        tau *= pow(4.0 / (tau * wide * sqrt(wide)), loose);
        if (mode == VIEW_THERMAL) albedo = mix(albedo, vec3(0.034, 0.027, 0.023), loose);  // cold slag stays visible
        else if (painted()) albedo += (0.10 * loose * (1.0 - smoothstep(0.7, 1.0, fr.quality.y))) * paintOf(p, l);
    }

    // Sub-pixel particles keep their total light by growing to one pixel and thinning out.
    float pixel = z * 2.0 / (fr.camPos.w * fr.target.y);
    float grown = max(radius, 1.1 * pixel);
    tau *= (radius * radius) / (grown * grown);
    tau = max(tau, 0.02 * condensed) * share / keep;
    // The fragment stage drops opacity below SPLAT_CUTOFF; end the quad exactly there.
    float inner = sqrt(max(1.0 - pow(SPLAT_CUTOFF / tau, 1.0 / 6.0), 0.0));
    vUv = corner * inner;

    vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w));
    vNormal = vec4(vec3(dot(n, fr.camRight.xyz), dot(n, fr.camUp.xyz), -dot(n, fr.camForward.xyz)) * (1.0 - loose),
                   max(smoothstep(0.06, 0.3, l.surface) * condensed, loose * (1.0 - fr.quality.y)));
    vEmission = vec4(emission, tau);
    vAlbedo = vec4(albedo, z);
    vec3 world = p.posH.xyz + (fr.camRight.xyz * vUv.x + fr.camUp.xyz * vUv.y) * grown;
    gl_Position = fr.viewProj * vec4(world, 1.0);
}

#version 460
// See rain.vert.
#include "particle.glsl"
#include "balls.glsl"
#include "noise.glsl"
#include "front.glsl"
#include "rain.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec4 vFire;
layout(location = 2) flat in vec4 vColor;
layout(location = 3) flat in vec4 vRing;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 ray = viewRay(vUv * 2.0 - 1.0), sum = vec3(0.0);
    float wall = 1e6;  // along the ray, where matter begins
    if (fr.quality.y < 1.0) {
        float d = ballDepth(vUv);
        if (d > 0.0) wall = fr.range.x / d;
    }
    if (fr.quality.y > 0.5) {
        float opacity = textureLod(sceneTex, vUv, 0.0).a;
        if (opacity > 0.5) wall = min(wall, textureLod(depthTex, vUv, 0.0).r / opacity);
    }
    wall /= dot(ray, fr.camForward.xyz);

    // The fireball: what of it is in front of the ground.
    vec3 o = fr.camPos.xyz - vFire.xyz;
    vec2 way = throughBall(o, ray, vFire.w);
    if (way.x > 0.0) {
        float s = way.x, from = way.y - s, open_ = clamp((wall - from) / (0.8 * s), 0.0, 1.0);
        // Billows: hot where it wells up, darker between.
        vec3 out_ = (o + ray * from) / vFire.w, seed = (vFire.xyz - fr.planet.xyz) * 9.0;
        float wells = 0.65 * noise(out_ * 2.6 + seed) + 0.35 * noise(out_ * 6.1 - seed);
        sum += vColor.rgb * (150.0 * wells * wells * wells * smoothstep(0.0, 0.55, s / vFire.w) * open_);
    }
    if (wall < 1e5) {
        vec3 at = fr.camPos.xyz + ray * wall, to = vFire.xyz - at, up = normalize(at - fr.planet.xyz);
        float q = length(to), edge = 1.0 - min(q / vColor.w, 1.0);
        float lit = max(dot(up, to) / max(q, 1e-4) + 0.1, 0.0) * vFire.w * vFire.w / (q * q + 0.25 * vFire.w * vFire.w);
        sum += vec3(0.105, 0.074, 0.058) * vColor.rgb * (260.0 * lit * edge * edge);
        float off = (q - vRing.w) / (0.05 * vRing.w + 0.12 * vFire.w);
        sum += vRing.rgb * (9.0 * exp(-off * off) * edge);
    }
    outColor = vec4(sum, 0.0);
}

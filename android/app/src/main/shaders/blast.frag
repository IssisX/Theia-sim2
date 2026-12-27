#version 460
// The flash of an impact and the hot vapor that squirts out sideways, in the plane where the bodies touch. That jet is
// far thinner than a particle, so it is drawn: where it is, how strong and how wide follow the blast the solver measured.
#include "particle.glsl"
#include "balls.glsl"
#include "blast.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

float hash(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}
float noise(vec3 p) {
    vec3 i = floor(p), f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    vec2 e = vec2(0.0, 1.0);
    return mix(mix(mix(hash(i), hash(i + e.yxx), f.x), mix(hash(i + e.xyx), hash(i + e.yyx), f.x), f.y),
               mix(mix(hash(i + e.xxy), hash(i + e.yxy), f.x), mix(hash(i + e.xyy), hash(i + e.yyy), f.x), f.y), f.z);
}

const int STEPS = 14;

// Light of the vapor along a ray up to `wall`, which is where matter begins.
vec3 vapor(int k, vec3 ray, float wall) {
    vec3 o = fr.camPos.xyz - fr.shell[k].xyz, axis = blastAxis(k);
    float R = fr.shell[k].w, b = dot(o, ray), inside = b * b - dot(o, o) + R * R;
    if (inside <= 0.0) return vec3(0.0);
    float t0 = max(-b - sqrt(inside), 0.0), t1 = min(-b + sqrt(inside), wall);
    float up = dot(ray, axis), high = dot(o, axis), slab = 0.42 * R;  // no vapor beyond that
    if (abs(up) < 1e-4) up = 1e-4;
    float ta = (-slab - high) / up, tb = (slab - high) / up;
    t0 = max(t0, min(ta, tb));
    t1 = min(t1, max(ta, tb));
    if (t1 <= t0) return vec3(0.0);
    vec3 sum = vec3(0.0);
    float dt = (t1 - t0) / float(STEPS);
    for (int i = 0; i < STEPS; ++i) {
        vec3 q = (o + ray * (t0 + dt * (float(i) + 0.5))) / R;
        float a = dot(q, axis);
        vec3 side = q - a * axis;
        float s = length(side);
        vec3 dir = side / max(s, 1e-3);
        // Fingers: long lumps that run outward, each at its own speed, torn into wisps.
        float coarse = noise(dir * 4.0 + axis * (5.0 * a) + 7.0), fine = noise(dir * 11.0 + axis * (9.0 * a - 3.0 * s) + 3.0 * coarse);
        float wisp = 1.0 - abs(2.0 * noise(dir * 21.0 + axis * (14.0 * a - 5.0 * s) + 4.0 * fine) - 1.0);
        float reach = 1.0 - 0.42 * coarse - 0.18 * fine, thick = 0.05 + 0.13 * s;
        float w = (1.0 - smoothstep(reach - 0.30, reach, s)) * smoothstep(0.05, 0.30, s) * exp(-a * a / (thick * thick));
        w *= (0.10 + 1.6 * fine * fine) * (0.25 + 1.8 * wisp * wisp * wisp) * (1.6 - s);
        float cool = clamp(s / reach, 0.0, 1.0);
        sum += w * mix(vec3(1.0, 0.80, 0.55), vec3(1.0, 0.26, 0.04), cool);
    }
    return sum * (60.0 * dt * fr.shellColor[k].x);
}

// The flash of the first moments blinds the eye wherever it comes from.
vec3 glare(int k, vec2 at) {
    vec3 rel = fr.shell[k].xyz - fr.camPos.xyz;
    float z = dot(rel, fr.camForward.xyz);
    if (z <= 0.0) return vec3(0.0);
    vec2 d = (at - vec2(fr.camUp.w, fr.camForward.w)) * vec2(fr.camRight.w, 1.0) -
             vec2(dot(rel, fr.camRight.xyz), -dot(rel, fr.camUp.xyz)) * fr.camPos.w / z;  // in half heights
    float size = 0.35 * fr.camPos.w / z, q = dot(d, d) / (size * size);
    return vec3(1.0, 0.82, 0.62) * (fr.flash[k / 4][k % 4] / ((1.0 + q) * sqrt(1.0 + 0.3 * q)));
}

void main() {
    vec3 ray = viewRay(vUv * 2.0 - 1.0), sum = vec3(0.0);
    float wall = 1e6, soft = fr.quality.y;
    if (soft < 1.0) {
        float d = ballDepth(vUv);
        if (d > 0.0) wall = fr.range.x / d;
    }
    if (soft > 0.5) {
        float opacity = textureLod(sceneTex, vUv, 0.0).a;
        if (opacity > 0.5) wall = min(wall, textureLod(depthTex, vUv, 0.0).r / opacity);
    }
    wall /= dot(ray, fr.camForward.xyz);
    for (int k = 0; k < MAX_SHELLS; ++k)
        if (blastAt(k)) sum += vapor(k, ray, wall) + glare(k, vUv * 2.0 - 1.0);
    outColor = vec4(sum, 0.0);
}

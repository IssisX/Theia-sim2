#version 460
// Where rock falls back to Earth: a fireball that grows, the light it throws on what is around, and a ring of vapor that
// runs outward over the ground. Drawn at a quarter of the resolution.
#include "particle_color.glsl"
#include "front.glsl"
#include "rain.glsl"
#include "shock.glsl"
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };

layout(location = 0) out vec2 vUv;
layout(location = 1) flat out vec4 vFire;   // center, radius
layout(location = 2) flat out vec4 vColor;  // its light, how far that reaches
layout(location = 3) flat out vec4 vRing;   // its light, radius

void main() {
    RenderParticle p = part[visible[(uint(gl_VertexIndex) >> 2) + fr.mode.z]];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    Look l = unpackLook(p);
    float t = shownTime(l.shock), ball = ballRadius(l.rho, l.iron), size = ball * landingSize(t);
    float light = fr.lamps.z * exp2(shockEnergy(l.shock) / 3.0) * landingPulse(t), cool = 1.0 - exp(-max(t, 0.0) / 0.06);
    vec3 up = normalize(p.posH.xyz - fr.planet.xyz), at = p.posH.xyz + up * (0.45 * size);
    vFire = vec4(at, size);
    vColor = vec4(mix(vec3(1.0, 0.90, 0.72), vec3(1.0, 0.34, 0.07), cool) * light, 16.0 * ball);
    float run = ball * (1.5 + 14.0 * (1.0 - exp(-max(t, 0.0) / 0.12)));
    vRing = vec4(mix(vec3(1.0, 0.72, 0.40), vec3(1.0, 0.30, 0.06), cool) * (light * exp(-max(t, 0.0) / 0.10)), run);

    // A square that covers all the light, wherever in the picture. Around the eye it is the whole picture.
    vec3 to = at - fr.camPos.xyz;
    float far = length(to), z = dot(to, fr.camForward.xyz), reach = vColor.w;
    if (z < 1.3 * reach) {
        gl_Position = vec4(corner, 0.0, z > -reach && light > 0.0 ? 1.0 : -1.0);
    } else {
        float wide = 1.05 * reach * far / sqrt(z * z - reach * reach);
        gl_Position = fr.viewProj * vec4(at + (fr.camRight.xyz * corner.x + fr.camUp.xyz * corner.y) * wide, 1.0);
    }
    vUv = gl_Position.xy / gl_Position.w * 0.5 + 0.5;
}

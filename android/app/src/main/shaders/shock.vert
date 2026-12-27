#version 460
// Matter in a shock as soft clouds that add up to a luminous sheet. Drops that fly free draw a streak of light behind
// them. Drawn at a quarter of the resolution.
#include "particle_color.glsl"
#include "front.glsl"
#include "shock.glsl"
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };

layout(location = 0) out vec4 vAt;           // where on the splat in radii, where in the picture
layout(location = 1) flat out vec4 vLight;   // rgb, view depth of the ball's near side
layout(location = 2) flat out vec2 vStreak;  // how much of the front the ray meets, length of the streak in radii

const float STREAK = 0.11;  // code time that a streak goes back

void main() {
    uint k = uint(gl_VertexIndex) >> 2;
    k += k - 3u * fr.mode.z;  // two words each
    RenderParticle p = part[visible[k]];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    Look l = unpackLook(p);
    float z = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz), ball = ballRadius(l.rho, l.iron);
    float loose = 1.0 - condensedShare(l.rho), light = frontLight(l.shock, loose);
    // Loose drops reach far with their kernels, but they shine as what they are.
    float radius = max(mix(1.8, 0.8, loose) * ball, 6.0 * z / (fr.camPos.w * fr.target.y));
    float column = fr.replay.z / (radius * radius);
    vLight = vec4(shockColor(l.shock, loose) * (400.0 * column * light), z - ball);

    vec3 back = unpackMotion(visible[k + 1u]) * (-STREAK * fr.shock.x * loose * clamp(shownTime(l.shock) / STREAK, 0.0, 1.0));
    vec2 way = vec2(dot(back, fr.camRight.xyz), dot(back, fr.camUp.xyz));
    float len = length(way);
    way = len > 1e-4 ? way / len : vec2(1.0, 0.0);
    vStreak = vec2(column * light * (1.0 - loose), len / radius);
    vAt.xy = vec2(corner.x > 0.0 ? 1.0 + vStreak.y : -1.0, corner.y);
    vec2 at = (way * vAt.x + vec2(-way.y, way.x) * vAt.y) * radius;
    gl_Position = fr.viewProj * vec4(p.posH.xyz + fr.camRight.xyz * at.x + fr.camUp.xyz * at.y, 1.0);
    vAt.zw = gl_Position.xy / gl_Position.w * 0.5 + 0.5;
}

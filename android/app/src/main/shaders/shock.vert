#version 460
// Matter in a shock as soft clouds that add up to a luminous sheet. Drops that fly free draw a streak of light behind
// them. Drawn at a quarter of the resolution.
#include "particle_color.glsl"
#include "front.glsl"
#include "shock.glsl"
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };

layout(location = 0) out vec4 vAt;           // where on the splat in radii, where in the picture
layout(location = 1) flat out vec4 vLight;   // rgb, view depth of the ball's near side
layout(location = 2) flat out vec3 vStreak;  // how much of the front the ray meets, length of the streak in radii, how fast
                                             // rock swallows it

const float STREAK = 0.11, TRAIL = 0.30;  // code time that a streak goes back, and the trail of rock that falls to Earth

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
    // A drop that passes close to the eye, seen from the ground, would draw a beam across the picture.
    float near = loose * smoothstep(0.03, 0.10, radius * fr.camPos.w / max(z, 1e-3));
    // What shines below the crust of a planet has to find its way out of the rock first, see composite.frag.
    float below = frontsBelow() && !l.rain ? (1.0 - loose) * smoothstep(0.55, 0.95, fr.shock.w) : 0.0;
    vLight = vec4(shockColor(l.shock, loose) * ((l.rain ? 1000.0 : 400.0) * column * light * (1.0 - near) * (1.0 - below)), z - ball);

    float since = l.rain ? TRAIL : fr.shock.x * min(max(shownTime(l.shock), 0.0), STREAK);
    vec3 back = unpackMotion(visible[k + 1u]) * (-since * loose);
    vec2 way = vec2(dot(back, fr.camRight.xyz), dot(back, fr.camUp.xyz));
    float len = length(way);
    way = len > 1e-4 ? way / len : vec2(1.0, 0.0);
    vStreak = vec3(column * light * (1.0 - loose), len / radius, l.rain ? 9.0 : fr.shock.y);
    vAt.xy = vec2(corner.x > 0.0 ? 1.0 + vStreak.y : -1.0, corner.y);
    vec2 at = (way * vAt.x + vec2(-way.y, way.x) * vAt.y) * radius;
    gl_Position = fr.viewProj * vec4(p.posH.xyz + fr.camRight.xyz * at.x + fr.camUp.xyz * at.y, 1.0);
    vAt.zw = gl_Position.xy / gl_Position.w * 0.5 + 0.5;
}

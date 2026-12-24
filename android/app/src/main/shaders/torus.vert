#version 460
// Roche-limit torus around Earth's equatorial plane, generated without vertex buffers.
#include "render_common.glsl"
layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec3 vWorld;
layout(location = 2) out float vDepth;
const int MAJOR = 160, MINOR = 14;
void main() {
    const ivec2 q[6] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(0, 1), ivec2(1, 0), ivec2(1, 1));
    int quad = gl_VertexIndex / 6;
    ivec2 c = ivec2(quad % MAJOR, quad / MAJOR) + q[gl_VertexIndex % 6];
    float u = float(c.x) / float(MAJOR) * 6.28318531;
    float v = float(c.y) / float(MINOR) * 6.28318531;
    vec3 radial = vec3(cos(u), sin(u), 0.0);
    vNormal = radial * cos(v) + vec3(0.0, 0.0, 1.0) * sin(v);
    vWorld = fr.planet.xyz + radial * fr.roche.x + vNormal * fr.roche.y;
    vDepth = dot(vWorld - fr.camPos.xyz, fr.camForward.xyz);
    gl_Position = fr.viewProj * vec4(vWorld, 1.0);
}

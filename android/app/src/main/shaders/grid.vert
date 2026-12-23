#version 460
#include "render_common.glsl"
layout(location = 0) out vec2 vPlane;
layout(location = 1) out float vDepth;
void main() {
    const vec2 q[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(-1, 1), vec2(-1, 1), vec2(1, -1), vec2(1, 1));
    vPlane = q[gl_VertexIndex] * 50.0;
    vec3 world = vec3(vPlane, 0.0);
    vDepth = dot(world - fr.camPos.xyz, fr.camForward.xyz);
    gl_Position = fr.viewProj * vec4(world, 1.0);
}

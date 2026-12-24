#version 460
#include "overlay_common.glsl"
layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorld;
layout(location = 2) in float vDepth;
layout(location = 0) out vec4 outColor;
void main() {
    vec3 v = normalize(fr.camPos.xyz - vWorld);
    float rim = 1.0 - abs(dot(normalize(vNormal), v));
    float a = (0.10 + 0.50 * rim * rim) * fr.roche.z * visibility(vDepth);
    outColor = vec4(vec3(0.96, 0.66, 0.22) * a, a);
}

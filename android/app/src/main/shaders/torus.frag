#version 460
#include "overlay_common.glsl"
layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vWorld;
layout(location = 2) in float vDepth;
layout(location = 0) out vec4 outColor;
void main() {
    vec3 v = normalize(fr.camPos.xyz - vWorld);
    float facing = abs(dot(normalize(vNormal), v)), rim = 1.0 - facing;
    // How many dots it is from here to its outline, where it would end in steps.
    float wide = fr.roche.y * fr.camPos.w * fr.output_.y / (2.0 * vDepth), inside = wide * (1.0 - sqrt(max(1.0 - facing * facing, 0.0)));
    float a = (0.14 + 0.50 * rim) * smoothstep(0.0, 1.2, inside) * fr.roche.z * visibility(vDepth);
    outColor = vec4(vec3(0.96, 0.66, 0.22) * a, a);
}

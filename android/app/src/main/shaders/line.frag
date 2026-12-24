#version 460
#include "overlay_common.glsl"
layout(location = 0) in vec4 vColor;
layout(location = 1) in vec4 vShape;
layout(location = 2) in vec2 vDepth;
layout(location = 0) out vec4 outColor;
void main() {
    float a = vColor.a * clamp(vShape.y + 0.5 - abs(vShape.x), 0.0, 1.0);
    if (vShape.w > 0.0) {
        float f = abs(fract(vShape.z / vShape.w) - 0.5) * vShape.w;
        a *= clamp(f - vShape.w * 0.22 + 0.5, 0.0, 1.0);
    }
    if (vDepth.y > 0.0) a *= mix(1.0, visibility(vDepth.x), vDepth.y);
    if (a < 0.003) discard;
    outColor = vec4(vColor.rgb * a, a);
}

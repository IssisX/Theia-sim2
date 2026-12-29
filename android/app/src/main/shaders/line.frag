#version 460
#include "overlay_common.glsl"
layout(location = 0) in vec4 vColor;
layout(location = 1) in vec4 vShape;
layout(location = 2) in vec3 vDepth;
layout(location = 0) out vec4 outColor;
void main() {
    float off = abs(vShape.x) - vShape.y, much = vColor.a;
    if (vShape.w > 0.0) {
        float f = abs(fract(vShape.z / vShape.w) - 0.5) * vShape.w;
        much *= clamp(f - vShape.w * 0.22 + 0.5, 0.0, 1.0);
    }
    if (vDepth.y > 0.0) much *= mix(1.0, visibility(vDepth.x), vDepth.y);
    float fill = much * clamp(0.5 - off, 0.0, 1.0), dark = vDepth.z > 0.0 ? 0.55 * much * (1.0 - smoothstep(0.0, vDepth.z, off)) : 0.0;
    float a = fill + dark * (1.0 - fill);
    if (a < 0.003) discard;
    outColor = vec4(vColor.rgb * fill, a);
}

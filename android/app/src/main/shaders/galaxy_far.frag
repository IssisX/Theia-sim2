#version 460
layout(location = 0) in flat vec4 vLight;
layout(location = 1) in flat vec4 vShape;
layout(location = 0) out vec4 outColor;

void main() {
    if (vLight.w > 0.0) {
        vec2 at = (gl_PointCoord - 0.5) * vShape.w;
        outColor = vec4(vLight.rgb * exp(-dot(at, at) * vLight.w), 0.0);
        return;
    }
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r = length(vec2(dot(d, vShape.xy), dot(d, vec2(-vShape.y, vShape.x)) * vShape.z));
    outColor = vec4(vLight.rgb * max(exp(-4.0 * r) - 0.018, 0.0) * 2.4, 0.0);
}

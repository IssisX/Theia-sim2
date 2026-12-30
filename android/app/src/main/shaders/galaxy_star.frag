#version 460
layout(location = 0) in flat vec4 vLight;
layout(location = 1) in flat float vSize;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 d = (gl_PointCoord - 0.5) * vSize;
    outColor = vec4(vLight.rgb * exp(-dot(d, d) * vLight.w), 0.0);
}

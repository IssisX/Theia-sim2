#version 460
// Adds up dust, see galaxy_dust.glsl.
layout(location = 0) in flat vec4 vDust;
layout(location = 0) out vec4 outFirst;
layout(location = 1) out vec4 outOther;

void main() {
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float w = max(1.0 - dot(d, d), 0.0), much = vDust.x * w * w;
    vec4 sum = vec4(much, much * vDust.y, much * vDust.y * vDust.y, 0.0);
    bool first = vDust.z < 0.5;
    outFirst = first ? sum : vec4(0.0);
    outOther = first ? vec4(0.0) : sum;
}

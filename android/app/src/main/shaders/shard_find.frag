#version 460
// Which of all the rocks is in front, without what it looks like. In debris seen from close by twenty lie behind each other.
#include "particle.glsl"
#include "rocks.glsl"
layout(depth_less) out float gl_FragDepth;

layout(location = 0) in vec3 vWay;
layout(location = 1) flat in vec4 vEye;
layout(location = 2) flat in vec2 vHow;
layout(location = 3) flat in uint vWho;
layout(location = 0) out uint outWho;

void main() {
    float best, vary;
    vec3 n, at;
    if (!nearestRock(vWay, vEye.xyz, hashId(vWho), int(vHow.x), vHow.y, best, vary, n, at)) discard;
    gl_FragDepth = fr.range.x / max(best * vEye.w, fr.range.x);
    outWho = vWho + 1u;
}

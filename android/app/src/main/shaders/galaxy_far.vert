#version 460
// Galaxies so far away that nothing about them ever changes. They are painted: none of them is calculated.
#include "particle.glsl"
layout(location = 0) out flat vec4 vLight;
layout(location = 1) out flat vec4 vShape;  // the way it is long, how much longer than wide, size

void main() {
    uint a = hashId(gl_VertexIndex * 3u + 11u), b = hashId(a ^ 0x9E3779B9u), c = hashId(b ^ 0x7F4A7C15u);
    float up = float(a & 0xFFFFu) / 32767.5 - 1.0, turn = 6.2831853 * float(a >> 16) / 65536.0, rare = float(b & 0xFFFFu) / 65535.0, old = float(b >> 16) / 65535.0,
          lies = 3.1415927 * float(c & 0xFFFFu) / 65535.0, flat_ = 1.0 + 2.4 * float(c >> 16) / 65535.0;
    vec3 way = vec3(sqrt(max(1.0 - up * up, 0.0)) * vec2(cos(turn), sin(turn)), up);
    float near = pow(rare, 9.0), size = fr.starlight.y * (4.0 + 12.0 * near), bright = 0.020 + 0.16 * pow(rare, 6.0);
    vec3 color = old < 0.5 ? mix(vec3(1.2, 0.70, 0.42), vec3(1.05, 0.93, 0.80), 2.0 * old) : mix(vec3(0.95, 0.97, 1.05), vec3(0.62, 0.82, 1.4), 2.0 * old - 1.0);
    vLight = vec4(color * bright * fr.space.x, 0.0);
    vShape = vec4(cos(lies), sin(lies), flat_, ceil(size));
    gl_PointSize = vShape.w;
    gl_Position = dot(way, fr.camForward.xyz) > 0.05 ? fr.viewProj * vec4(fr.camPos.xyz + way * (100.0 * fr.range.x), 1.0) : vec4(2.0, 2.0, 0.5, 1.0);
}

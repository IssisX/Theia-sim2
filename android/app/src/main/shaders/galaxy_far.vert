#version 460
// What is painted behind the galaxies, none of it is calculated: others so far away that nothing about them ever changes. And on
// Earth the stars around the Sun, which are far too small a part of what is calculated.
#include "particle.glsl"
#include "galaxy_point.glsl"
layout(location = 0) out flat vec4 vLight;  // a: 0 = a galaxy, else how fast the light of a star fades, per square of a dot
layout(location = 1) out flat vec4 vShape;  // the way it is long, how much longer than wide, size

void main() {
    uint a = hashId(gl_VertexIndex * 3u + 11u), b = hashId(a ^ 0x9E3779B9u), c = hashId(b ^ 0x7F4A7C15u);
    float up = float(a & 0xFFFFu) / 32767.5 - 1.0, turn = 6.2831853 * float(a >> 16) / 65536.0, rare = float(b & 0xFFFFu) / 65535.0, old = float(b >> 16) / 65535.0;
    vec3 way = vec3(sqrt(max(1.0 - up * up, 0.0)) * vec2(cos(turn), sin(turn)), up);
    bool star = gl_VertexIndex >= GALAXY_FAR;
    if (star) {
        // Few are bright, and those are the hot ones and the giants.
        float bright = min(0.09 * pow(max(1.0 - rare, 1e-5), -0.78), 14.0), size = fr.starlight.y * (1.0 + 0.16 * log2(max(bright, 1.0))), fades = 0.5 / (size * size);
        vec3 color = fr.phaseColor[old < 0.3 ? LIGHT_OF_GIANTS : old < 0.62 ? LIGHT_OF_SUNS : LIGHT_OF_HOT].rgb;
        vLight = vec4(mix(vec3(1.0), color, 0.8) * (bright * fr.sortMass.w * fades / 3.1415927 * fr.space.x * fr.ground.w), fades);
        vShape = vec4(1.0, 0.0, 1.0, pointOf(max(ceil(4.4 * size), 2.0)));
    } else {
        float lies = 3.1415927 * float(c & 0xFFFFu) / 65535.0, flat_ = 1.0 + 2.4 * float(c >> 16) / 65535.0;
        float near = pow(rare, 9.0), size = fr.starlight.y * (4.0 + 12.0 * near), bright = 0.020 + 0.16 * pow(rare, 6.0);
        vec3 color = old < 0.5 ? mix(vec3(1.2, 0.70, 0.42), vec3(1.05, 0.93, 0.80), 2.0 * old) : mix(vec3(0.95, 0.97, 1.05), vec3(0.62, 0.82, 1.4), 2.0 * old - 1.0);
        vLight = vec4(color * (bright * fr.space.x * (1.0 - fr.ground.w)), 0.0);
        vShape = vec4(cos(lies), sin(lies), flat_, pointOf(ceil(size)));
    }
    gl_PointSize = vShape.w;
    gl_Position = dot(way, fr.camForward.xyz) > 0.05 ? fr.viewProj * vec4(fr.camPos.xyz + way * (100.0 * fr.range.x), 1.0) : vec4(2.0, 2.0, 0.5, 1.0);
}

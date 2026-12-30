#version 460
// An arc of gas that stands on a star, see STAR_ARCS: as much of the picture as it may cover.
#include "space.glsl"
#include "fit.glsl"
#include "cover.glsl"
#include "air_of_star.glsl"
layout(location = 0) flat out vec4 vEye;     // see fit.glsl
layout(location = 1) flat out vec4 vAhead;
layout(location = 2) flat out vec4 vAside;
layout(location = 3) flat out vec4 vAbove;
layout(location = 4) flat out vec4 vFoot;    // the middle between its feet, how far those are apart
layout(location = 5) flat out vec4 vUp;      // away from the star there, how much of its air is left
layout(location = 6) flat out vec4 vWay;     // from one foot to the other, where the disc of the star ends
layout(location = 7) flat out vec4 vAcross;  // across both, how much smaller matter was at first
layout(location = 8) flat out vec4 vShape;   // where its threads are taken from, 1 if it is a dull one
layout(location = 9) flat out vec2 vFar;     // how far away the star is, and how large

void main() {
    uint k = uint(gl_InstanceIndex) / STAR_ARCS, j = uint(gl_InstanceIndex) % STAR_ARCS, o = k * STAR_VECS;
    vec3 up = fr.arc[j].xyz, way = fr.arcWay[j].xyz;
    float apart = fr.arc[j].w, rim = fit[o + 11u].x, far = starDepth(k), turn = 6.2831853 / (GRAIN_LIFE * float(GRAIN_TURNS)) * fr.space.y;
    vEye = fit[o + 7u];
    vAhead = fit[o + 8u];
    vAside = fit[o + 9u];
    vAbove = fit[o + 10u];
    vFoot = vec4(up * (rim - 0.12 * apart), apart);
    vUp = vec4(up, airLeft(o) * airLeft(fit[o + 12u], up));
    vWay = vec4(way, rim);
    vAcross = vec4(cross(up, way), fit[o + 1u].w);
    vShape = vec4(vec3(0.0, 0.0, 0.137 * float(j)) + 0.3 * vec3(cos(turn), sin(turn), 0.0) * (0.05 * (1.0 - fr.space.w)), j < 6u ? 0.0 : 1.0);
    vFar = vec2(far, fr.star[k].w);
    vec4 box = NOWHERE;
    if (far > pc.after && far <= pc.until && vUp.w > 0.0) box = boxNear(o, vFoot.xyz, 2.0 * apart);
    gl_Position = cornerOf(box, gl_VertexIndex, pc.texel);
}

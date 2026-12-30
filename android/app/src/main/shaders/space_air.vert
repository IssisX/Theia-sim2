#version 460
// The air of a star around its disc, and the bright point that a star is from afar: as much of the picture as that may cover.
#include "space.glsl"
#include "fit.glsl"
#include "cover.glsl"
#include "air_of_star.glsl"
layout(location = 0) flat out vec4 vEye;     // see fit.glsl
layout(location = 1) flat out vec4 vAhead;
layout(location = 2) flat out vec4 vAside;
layout(location = 3) flat out vec4 vAbove;
layout(location = 4) flat out vec4 vPoint;   // from the eye to where it is seen from afar, how bright it is there
layout(location = 5) flat out vec4 vColor;   // of its light, its radius
layout(location = 6) flat out vec4 vLook;    // how much of its air is left, where its disc ends, how far away it is, how much smaller its matter has it
layout(location = 7) flat out vec4 vSway;    // which way its rays sway, how large one dp is
layout(location = 8) flat out vec4 vSide;    // which side of it is calm, see airLeft()
layout(location = 9) flat out uint vStar;    // where it stands in fit[]

void main() {
    uint k = uint(gl_InstanceIndex), o = k * STAR_VECS;
    float far = starDepth(k), radius = fr.star[k].w, whole = airLeft(o);
    vEye = fit[o + 7u];
    vAhead = fit[o + 8u];
    vAside = fit[o + 9u];
    vAbove = fit[o + 10u];
    vPoint = vec4(fit[o + 6u].xyz - fr.camPos.xyz, fr.starColor[k].w);
    vColor = vec4(fr.starColor[k].rgb, radius);
    vLook = vec4(whole, fit[o + 11u].x, far, fit[o + 1u].w);
    float turn = 6.2831853 / (GRAIN_LIFE * float(GRAIN_TURNS)) * fr.space.y;
    vSway = vec4(vec2(cos(turn), sin(turn)) * (0.05 * (1.0 - fr.space.w)), 0.5 * fr.camPos.w * fr.output_.y / fr.output_.z, 0.0);
    vSide = fit[o + 12u];
    vStar = o;

    vec4 box = NOWHERE;
    if (far > pc.after && far <= pc.until) {
        // From afar, up to POINT_REACH around it.
        float dist = length(vPoint.xyz), disc = vSway.z * radius / dist, reach = pc.which == FIRST ? SMALL_DISC : POINT_DISC;
        if (vPoint.w > 0.0 && disc < reach) box = bothOf(box, boxOf(vPoint.xyz, dist * POINT_REACH / length(vec2(POINT_REACH, vSway.z))));
        if (whole > 0.0 && pc.which != FIRST) box = bothOf(box, boxNear(o, vec3(0.0), AIR_REACH));
    }
    gl_Position = cornerOf(box, gl_VertexIndex, pc.texel);
}

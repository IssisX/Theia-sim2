#version 460
// An arc of gas that a magnetic field holds above a star.
#include "space.glsl"
#include "fit.glsl"
layout(location = 0) flat in vec4 vEye;
layout(location = 1) flat in vec4 vAhead;
layout(location = 2) flat in vec4 vAside;
layout(location = 3) flat in vec4 vAbove;
layout(location = 4) flat in vec4 vFoot;
layout(location = 5) flat in vec4 vUp;
layout(location = 6) flat in vec4 vWay;
layout(location = 7) flat in vec4 vAcross;
layout(location = 8) flat in vec4 vShape;
layout(location = 9) flat in vec2 vFar;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 uv = placeOf(gl_FragCoord.xy), at = fromMiddle(uv);
    vec4 ahead = vAhead + vAside * at.x + vAbove * at.y;
    Past p = pastStar(vEye.xyz, ahead.xyz);
    float rim = vWay.w, apart = vFoot.w, facing = sqrt(max(1.0 - p.b * p.b / (rim * rim), 0.0)), there = vUp.w;
    // In front of the disc the ray meets it a little above that.
    float skin = p.b < rim ? p.along - facing * (rim + 0.05) : 1e9;
    vec3 d = (vEye.xyz + p.ray * min(dot(vFoot.xyz - vEye.xyz, p.ray), skin) - vFoot.xyz) / apart;
    float r2 = dot(d, d);
    if (r2 > 4.0 || p.along <= 0.0 || p.b > rim + 1.0) discard;
    if (cutOpen()) {  // that half is gone, and its air too
        float top = aboveCut(fr.camPos.xyz), fall = (top - ahead.w) / p.far;
        if (top > fall * (p.along - rim * facing)) discard;
        there *= smoothstep(-0.04, 0.04, (p.along * fall - top) * vAcross.w);
    }
    // Over the gas of the star, or in front of what is farther away.
    vec2 gas = gasHere(uv);
    if ((gas.x > 0.0 && gas.y >= 0.995 * vFar.x - 1.3 * vFar.y) != (pc.which == FIRST)) discard;
    // Between the poles of a magnet, one apart, the lines of the field are where this is the same.
    vec3 one = d + 0.5 * vWay.xyz, two = d - 0.5 * vWay.xyz;
    float flux = dot(one, vWay.xyz) / max(length(one), 1e-4) - dot(two, vWay.xyz) / max(length(two), 1e-4);
    float line = sqrt(max(1.0 / (flux * flux + 1e-4) - 0.25, 0.0));  // how far from the poles it goes
    float turned = atan(dot(vAcross.xyz, d), dot(vUp.xyz, d)), size = vEye.w * dotAngle();
    vec4 pattern = grain(vec3(0.75 * line, 0.05 * turned, 0.0) + vShape.xyz, log2(1.5 * size / apart * (1.0 + line)), 1.0);
    float glow = (vShape.w > 0.5 ? smoothstep(0.35, 0.80, pattern.g) : smoothstep(0.50, 0.74, pattern.a)) * exp(-2.2 * max(line - 0.4, 0.0));
    glow *= there * (1.0 - smoothstep(2.5, 4.0, r2)) * (1.0 - smoothstep(0.0, 0.22, facing)) * (p.b > rim ? smoothstep(0.0, 0.004 + size, p.b - rim) : 1.0);
    outColor = vec4(glow * (vShape.w > 0.5 ? vec3(0.85, 0.20, 0.08) : vec3(1.20, 0.72, 0.34)), 0.0);
}

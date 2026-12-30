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
    float rim = vWay.w, apart = vFoot.w, facing = p.along > 0.0 ? sqrt(max(1.0 - p.b * p.b / (rim * rim), 0.0)) : 0.0;
    float foot = dot(vFoot.xyz - vEye.xyz, p.ray), there = vUp.w * smoothstep(0.0, 0.5, foot / apart);  // where the ray is nearest to it
    vec3 d = (vEye.xyz + p.ray * foot - vFoot.xyz) / apart;
    float r2 = dot(d, d);
    if (r2 > 4.0 || foot <= 0.0 || p.b > rim + 1.0) discard;
    if (cutOpen()) {  // that half is gone, and its air too
        float top = aboveCut(fr.camPos.xyz), fall = -ahead.w / p.far;
        if (top > fall * (p.along - rim * facing)) discard;
        there *= smoothstep(-0.04, 0.04, (p.along * fall - top) * vAcross.w);
    }
    // The disc hides what is farther away than it.
    float disc = p.along - rim * facing;
    if (facing > 0.0) there *= 1.0 - smoothstep(0.0, 0.5, (foot - disc) / apart);
    // It lies over the gas of its star, and over what is farther away. All other gas hides it. In radii: how far behind it that is.
    vec2 gas = gasHere(uv);
    float behind = (1.005 * gas.y - min(foot, disc) / p.far) / vFar.y, least = mix(-0.30, 0.0, smoothstep(0.0, 0.05, p.b - rim));
    float over = gas.x > 0.0 ? smoothstep(least, least + 0.15, behind) : 0.0;
    there *= pc.which == FIRST ? over : 1.0 - over;
    if (there <= 0.0) discard;
    // Between the poles of a magnet, one apart, the lines of the field are where this is the same.
    vec3 one = d + 0.5 * vWay.xyz, two = d - 0.5 * vWay.xyz;
    float flux = dot(one, vWay.xyz) / max(length(one), 1e-4) - dot(two, vWay.xyz) / max(length(two), 1e-4);
    float line = sqrt(max(1.0 / (flux * flux + 1e-4) - 0.25, 0.0));  // how far from the poles it goes
    float turned = atan(dot(vAcross.xyz, d), dot(vUp.xyz, d)), size = vEye.w * dotAngle();
    vec4 pattern = grain(vec3(0.75 * line, 0.05 * turned, 0.0) + vShape.xyz, log2(1.5 * size / apart * (1.0 + line)), 1.0);
    float glow = (vShape.w > 0.5 ? smoothstep(0.35, 0.80, pattern.g) : smoothstep(0.50, 0.74, pattern.a)) * exp(-2.2 * max(line - 0.4, 0.0));
    glow *= there * (1.0 - smoothstep(2.5, 4.0, r2)) * (1.0 - smoothstep(0.0, 0.22, facing));
    outColor = vec4(glow * (vShape.w > 0.5 ? vec3(0.85, 0.20, 0.08) : vec3(1.20, 0.72, 0.34)), 0.0);
}

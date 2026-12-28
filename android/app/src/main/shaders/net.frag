#version 460
// The ground below the skin of a planet, see net.vert.
#include "particle.glsl"
#include "light.glsl"
#include "front.glsl"
#include "world.glsl"
#include "crust.glsl"
#include "shock.glsl"

layout(location = 0) in vec3 vHome;
layout(location = 1) in vec4 vWay;
layout(location = 2) in mat3 vOut;
layout(location = 5) in vec4 vHeat;
layout(location = 6) in vec4 vLight;
layout(location = 7) in vec4 vPlace;
layout(location = 8) flat in uint vPart;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;
layout(depth_less) out float gl_FragDepth;

void main() {
    if (vPlace.w < 0.5) discard;
    uint who = vPart >> 1;
    iron = (vPart & 1u) != 0u;
    theia = who == 1u;
    edge = ball = iron ? fr.world[who].y : fr.world[who].x;
    middle = vec3(0.0);
    amp = iron ? 0.0 : edge;
    knobs = 0.0;
    float hurt = smoothstep(1.02, 1.14, vHeat.y);
    torn = hurt;

    vec3 way = vWay.xyz, eye = vHome - way;
    float a = dot(way, way), along = -dot(eye, way) / a;
    vec3 nearest = eye + way * along;
    float past = dot(nearest, nearest), outer = ball + amp * RELIEF_HIGH;
    if (past >= outer * outer) discard;
    float t = along - sqrt((outer * outer - past) / a);
    vec3 r = eye + way * t;
    vec2 lod = levelOf(r);
    if (amp > 0.0 && !findGround(eye, way, along, past, outer, lod, t)) discard;
    r = eye + way * t;
    vec3 here = fr.camPos.xyz + (vPlace.xyz - fr.camPos.xyz) * t;
    if (cutOpen() && aboveCut(here) > 0.0) discard;
    gl_FragDepth = fr.range.x / max(t * vWay.w, fr.range.x);

    vec4 map = paintAt(r, lod.x), around = paintAt(r, lod.x + 3.5), slope = slopesAt(r, lod.x);
    vec3 plain = normalize(r), lean = iron ? vec3(0.0) : slope.xyz * 2.0 - 1.0;
    vec3 n = normalize(vOut * normalize(plain + lean)), flat_ = normalize(vOut * plain);
    vec3 ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);
    float facing = max(-dot(n, ray), 0.0);

    float up = dot(flat_, fr.sun.xyz), day = max(dot(n, fr.sun.xyz), 0.0) * smoothstep(-0.08, 0.10, up);
    if (day > 0.0 && amp > 0.0) day *= openTo(normalize(fr.sun.xyz * vOut), r, outer, lod);
    vec3 sun = vec3(fr.light.x * day);
    if ((fr.mode.y & LOOK_SUN) != 0u && day > 0.0) sun *= otherShade(who, here) * sunThrough(who, up);
    float sunk = max(around.b - map.b, 0.0) * (RELIEF_HIGH - RELIEF_LOW), sky = 1.0 / (1.0 + 90.0 * sunk);

    vec3 c;
    if (fr.mode.x == VIEW_THERMAL) {
        float kelvin = vHeat.x, melted = smoothstep(2300.0, 3800.0, kelvin);
        vec3 rock, glow;
        if (iron) {
            rock = vec3(0.050, 0.075, 0.090);
            vec4 g = sampleRamp(RAMP_IRON, kelvin / RAMP_MAX_KELVIN);
            glow = g.rgb * g.w;
        } else groundLook(map, slope.a, around.g, kelvin, melted, kelvin, vec3(0.105, 0.075, 0.058), rock, glow);
        if (vLight.a > 0.0) glow += shockColor(vHeat.z, vHeat.w, 0.0) * (16.0 * vLight.a * frontLight(vHeat.z, vHeat.w, 0.0));
        glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));
        if (iron) glow *= 0.10 + 1.25 * pow(facing, 2.6);
        c = glow + rock * (fr.light.y * (iron ? 1.0 : sky) + sun + vLight.rgb);
        c = overCore(c, map, melted, gl_FragDepth);
    } else {
        c = vLight.rgb * (0.34 + 0.72 * day) * (0.75 + 0.5 * map.r) * mix(1.0, sky, 0.6);
        c = overCore(c, map, 1.0, gl_FragDepth);
    }
    outColor = vec4(c, 1.0);
    outGlow = outColor;
}

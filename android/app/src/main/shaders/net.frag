#version 460
#extension GL_EXT_control_flow_attributes : require
// The ground below the skin of a planet, see net.vert.
#include "particle.glsl"
#include "light.glsl"
#include "front.glsl"
#include "world.glsl"
#include "crust.glsl"
#include "shock.glsl"
#include "crack.glsl"

layout(location = 0) in vec3 vHome;
layout(location = 1) in vec4 vWay;
layout(location = 2) in mat3 vOut;
layout(location = 5) in vec4 vHeat;
layout(location = 6) in vec4 vLight;
layout(location = 7) in vec4 vPlace;
layout(location = 8) flat in uint vPart;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;

void main() {
    if (vPlace.w < 0.5) discard;
    uint who = vPart >> 1;
    iron = (vPart & 1u) != 0u;
    standOn(who);
    edge = iron ? fr.world[who].y : fr.world[who].x;
    middle = vec3(0.0);
    amp = iron ? 0.0 : edge;
    torn = filmed() ? smoothstep(1.02, 1.14, vHeat.y) : 0.0;
    if (painted()) dyed = crustPaint(vPart, vHeat.x);

    vec3 way = vWay.xyz, eye = vHome - way;
    float a = dot(way, way), along = -dot(eye, way) / a;
    vec3 nearest = eye + way * along;
    float past = dot(nearest, nearest), outer = edge + amp * RELIEF_HIGH;
    if (past >= outer * outer) discard;
    float t = along - sqrt((outer * outer - past) / a);
    float lod = levelOf(eye + way * t);
    if (amp > 0.0 && !findGround(eye, way, along, past, outer, lod, t)) discard;
    vec3 r = eye + way * t, here = fr.camPos.xyz + (vPlace.xyz - fr.camPos.xyz) * t;
    if (cutOpen() && aboveCut(here) > 0.0) discard;
    gl_FragDepth = fr.range.x / max(t * vWay.w, fr.range.x);

    vec4 map = paintAt(r, lod), around = paintAt(r, lod + 3.0), slope = slopesAt(r, lod);
    vec3 plain = normalize(r), lean = iron ? vec3(0.0) : slope.xyz;
    vec3 n = normalize(vOut * normalize(plain + lean)), flat_ = normalize(vOut * plain);
    vec3 ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);
    float open_ = dot(flat_, fr.sun.xyz) > -0.08 && amp > 0.0 ? openTo(normalize(fr.sun.xyz * vOut), r, outer, lod) : 1.0;
    bool hot = filmed();
    vec3 shine = hot && vLight.a > 0.0 ? shockColor(vHeat.z, vHeat.w, 0.0) * (16.0 * vLight.a * frontLight(vHeat.z, vHeat.w, 0.0)) : vec3(0.0);
    vec4 own = hot ? vec4(vHeat.xy, 0.0, 0.0) : vec4(vLight.rgb, 0.0);
    vec3 c = groundLight(who, here, ray, n, flat_, map, around, slope.a, open_, own, 0.0, shine, hot ? vLight.rgb : vec3(0.0), gl_FragDepth);
    float fine = 1.2 * max(length(fwidth(r)) / edge, 1e-5);
    if (hot && amp > 0.0) {
        mat3 out_ = calmed(vOut);
        float grown = grownMost(out_, plain);
        if (grown > crustBears()) c = cracked(c, r / edge, normalize(way), fine, out_, grown, vHeat.x, map.r);
    }
    outColor = vec4(c, 1.0);
    outGlow = vec4(0.0);  // no liquid: this is closed already
}

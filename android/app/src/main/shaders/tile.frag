#version 460
// A piece of the crust of a planet, see tile.vert: where the ray through this pixel meets the ground of it, what lies
// there, and the light that falls on it.
#include "particle.glsl"
#include "light.glsl"
#include "world.glsl"
#include "crust.glsl"

layout(location = 0) in vec3 vWay;
layout(location = 1) flat in vec4 vEye;
layout(location = 2) flat in vec4 vAxis;
layout(location = 3) flat in vec4 vForm;
layout(location = 4) flat in vec4 vOwn;
layout(location = 5) flat in vec3 vShock;
layout(location = 6) flat in vec3 vLamps;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;

void main() {
    uint kind = uint(vForm.z + 0.5), who = kind >> 1, f = fitOf(kind);
    iron = (kind & 1u) != 0u;
    standOn(who);
    edge = vEye.w;
    middle = vAxis.xyz * vForm.x;
    amp = iron ? 0.0 : edge;
    torn = filmed() ? smoothstep(1.02, 1.14, vOwn.y) : 0.0;
    if (painted()) dyed = unpackPaint(vOwn.z);

    // The point of the ray that comes nearest to the center, and from there back to the height of the highest mountain.
    float a = dot(vWay, vWay), along = -dot(vEye.xyz, vWay) / a;
    vec3 nearest = vEye.xyz + vWay * along;
    float past = dot(nearest, nearest), outer = edge + amp * RELIEF_HIGH;
    float t = along - sqrt(max(outer * outer - past, 0.0) / a);
    vec3 r = vEye.xyz + vWay * t, own = middle + r - vAxis.xyz * vAxis.w;
    float lod = levelOf(r);
    if (past >= outer * outer || dot(own, own) > vForm.y * vForm.y) discard;
    if (amp > 0.0 && !findGround(vEye.xyz, vWay, along, past, outer, lod, t)) discard;
    r = vEye.xyz + vWay * t;
    vec3 q = middle + r, ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);
    vec3 here = fr.camPos.xyz + ray * (t * vForm.w / dot(ray, fr.camForward.xyz));
    if (cutOpen() && aboveCut(here) > 0.0) discard;
    gl_FragDepth = fr.range.x / max(t * vForm.w, fr.range.x);

    // The crust is thin: deeper down it is the rock that the crust came from.
    float below = smoothstep(0.35, 1.25, (edge - length(q)) / fr.world[who].z - 0.05 * edge / fr.world[who].z);
    vec4 map = paintAt(q, lod), around = paintAt(q, lod + 3.0), slope = slopesAt(q, lod);
    vec3 plain = normalize(r), lean = iron ? vec3(0.0) : slope.xyz;
    vec3 n = normalize(squareTo(f, normalize(plain + lean))), flat_ = normalize(squareTo(f, plain));
    float open_ = dot(flat_, fr.sun.xyz) > -0.08 && amp > 0.0 ? openTo(normalize(turnedBack(f, fr.sun.xyz)), r, outer, lod) : 1.0;
    outColor = vec4(groundLight(who, here, ray, n, flat_, map, around, slope.a, open_, vOwn, below, vShock, vLamps, gl_FragDepth), 1.0);
    outGlow = vec4(0.0);  // no liquid, as in net.frag
}

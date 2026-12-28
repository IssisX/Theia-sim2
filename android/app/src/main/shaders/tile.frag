#version 460
// A piece of a planet, see tile.vert: where the ray through this pixel meets the ground of it, what lies there, and the
// light that falls on it.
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
layout(location = 6) flat in vec4 vLamps;
layout(location = 7) flat in vec4 vBody;
layout(location = 8) flat in vec4 vTumble;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;
layout(depth_less) out float gl_FragDepth;

void main() {
    uint kind = uint(vBody.w + 0.5), who = kind >> 1, f = fitOf(kind);
    iron = (kind & 1u) != 0u;
    theia = who == 1u;
    float broken = vForm.z;
    edge = iron ? fr.world[who].y : fr.world[who].x;
    ball = vEye.w;
    middle = vAxis.xyz * vAxis.w;
    amp = iron ? 0.0 : edge * (1.0 - broken);
    torn = fr.mode.x == VIEW_THERMAL ? smoothstep(1.02, 1.14, vOwn.y) : 0.0;
    // Knobs are only for lumps that are large enough to show them.
    float pixel = 2.0 * vForm.w / (fr.camPos.w * fr.target.y);
    knobs = 0.75 * ball * broken * smoothstep(5.0, 10.0, ball / pixel);
    tumble = vTumble;

    // The point of the ray that comes nearest to the center, and from there back to the height of the highest mountain.
    float a = dot(vWay, vWay), along = -dot(vEye.xyz, vWay) / a;
    vec3 nearest = vEye.xyz + vWay * along;
    float past = dot(nearest, nearest), outer = ball + amp * RELIEF_HIGH + 0.1 * knobs;
    float t = along - sqrt(max(outer * outer - past, 0.0) / a);
    vec3 r = vEye.xyz + vWay * t, own = middle + r - vAxis.xyz * vForm.x;
    vec2 lod = levelOf(r);
    if (past >= outer * outer || dot(own, own) > vForm.y * vForm.y) discard;
    if ((amp > 0.0 || knobs > 0.0) && !findGround(vEye.xyz, vWay, along, past, outer, lod, t)) discard;
    r = vEye.xyz + vWay * t;
    vec3 q = middle + r;
    gl_FragDepth = fr.range.x / max(t * vForm.w, fr.range.x);

    vec4 map = paintAt(q, lod.x), around = paintAt(q, lod.x + 3.5), slope = slopesAt(q, lod.x);
    // The crust is thin: a piece that comes loose shows on its other side the rock that was below.
    float below = smoothstep(0.35, 1.25, (edge - length(q)) / fr.world[who].z - 0.05 * edge / fr.world[who].z * (1.0 - broken));
    vec3 plain = normalize(r), lean = (slope.xyz * 2.0 - 1.0) * (iron ? 0.0 : 1.0 - below);
    vec4 lump = vec4(0.5, 0.0, 0.5, 0.0);
    if (broken > 0.0 || below > 0.0) {
        vec3 side = tumbled(plain, 1.0);
        lump = paintAt(side, lod.y);
        lean += tumbled(slopesAt(side, lod.y).xyz * 2.0 - 1.0, -1.0) * max(below, broken) * (iron ? 0.4 : 0.8);
    }
    vec3 n = normalize(squareTo(f, normalize(plain + lean)));
    vec3 flat_ = normalize(mix(normalize(squareTo(f, plain)), vBody.xyz, broken * vLamps.w));
    vec3 ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);
    float facing = max(-dot(n, ray), 0.0);

    // The sun, and what stands in its way: mountains, the other planet, the air.
    float up = dot(flat_, fr.sun.xyz), day = max(dot(n, fr.sun.xyz), 0.0) * smoothstep(-0.08, 0.10, up);
    if (day > 0.0 && (amp > 0.0 || knobs > 0.0)) day *= openTo(normalize(turnedBack(f, fr.sun.xyz)), r, outer, lod);
    vec3 sun = vec3(fr.light.x * day);
    if ((fr.mode.y & LOOK_SUN) != 0u && day > 0.0) {
        vec3 p = fr.camPos.xyz + ray * (t * vForm.w / dot(ray, fr.camForward.xyz));
        sun *= otherShade(who, p) * mix(sunThrough(who, up), vec3(1.0), broken);
    }
    float sunk = max(around.b - map.b, 0.0) * (RELIEF_HIGH - RELIEF_LOW), sky = 1.0 / (1.0 + 90.0 * sunk);
    vec3 even = vec3(fr.light.y * (iron ? 1.0 : sky));

    vec3 c;
    if (fr.mode.x == VIEW_THERMAL) {
        float kelvin = vOwn.x, melted = max(below, smoothstep(2300.0, 3800.0, kelvin));
        vec3 rock, glow;
        if (iron) {
            rock = vec3(0.050, 0.075, 0.090);
            vec4 g = sampleRamp(RAMP_IRON, kelvin / RAMP_MAX_KELVIN);
            glow = g.rgb * g.w * mix(1.0, 0.7 + 0.6 * lump.r, broken);
        } else {
            // What was torn open cools from the outside too: plates form on it, and between them it goes on glowing.
            float plates = 1.0 - smoothstep(2100.0, 4200.0, kelvin), seam = max(smoothstep(0.10, 0.55, lump.g * lump.g), 0.8 * smoothstep(0.45, 0.95, lump.a));
            float inside = kelvin * mix(1.0, mix(0.52, 1.12, seam), plates) * (0.90 + 0.20 * lump.r);
            groundLook(map, slope.a, around.g, kelvin, melted, inside, vec3(0.105, 0.075, 0.058) * (0.5 + 1.1 * lump.r), rock, glow);
        }
        glow += vShock;
        glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));
        if (iron) glow *= mix(0.10 + 1.25 * pow(facing, 2.6), 0.30 + 0.80 * facing * facing, broken);
        c = glow * mix(1.0, 0.30 + 0.80 * facing * facing, iron ? 0.0 : broken) + rock * (even + sun + vLamps.rgb);
        c = overCore(c, map, max(broken, smoothstep(2300.0, 3800.0, kelvin)), gl_FragDepth);
    } else {
        c = vOwn.rgb * (0.34 + 0.72 * day) * mix(1.0, 0.75 + 0.5 * map.r, 1.0 - below) * mix(1.0, sky, 0.6);
        c = overCore(c, map, 1.0, gl_FragDepth);
    }
    // Contact shading: the part of a lump that points into its body lies in the gap between neighbors.
    c *= mix(1.0, smoothstep(-0.25, 0.85, dot(n, vBody.xyz)), 0.72 * vLamps.w * broken);
    outColor = vec4(c * vOwn.w, 1.0);
    outGlow = outColor;
}

// The look of a handful of broken rocks, see shard.frag.
// FOUND: only where shard_find.frag has found one of them in front of all others.
#include "particle.glsl"
#include "light.glsl"
#include "world.glsl"
#include "crust.glsl"
#include "rocks.glsl"
#ifdef FOUND
layout(early_fragment_tests) in;
layout(set = 2, binding = 2) uniform usampler2D frontTex;  // whose rock is in front, see shard_find.frag
#endif

layout(location = 0) in vec3 vWay;
layout(location = 1) flat in vec4 vEye;
layout(location = 2) flat in vec4 vTurn;
layout(location = 3) flat in vec4 vOwn;
layout(location = 4) flat in vec4 vShock;
layout(location = 5) flat in vec4 vLamps;
layout(location = 6) flat in vec4 vBody;
layout(location = 7) flat in uvec2 vKind;
layout(location = 8) flat in vec4 vCell;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;

vec3 turnBack(vec3 v) { return v + 2.0 * cross(vTurn.xyz, cross(vTurn.xyz, v) - vTurn.w * v); }

#ifndef FOUND
// The face of a cut goes straight through the matter. Of all the cells that claim a spot of it the nearest one wins: depth
// grows with the distance. While a planet is whole, its ground and its core end the cells where they lay at home.
void cellFace() {
    vec3 ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);
    float s = (fr.planet.z - fr.camPos.z) / (abs(ray.z) < 1e-5 ? 1e-5 : ray.z);
    if (s <= 0.0) discard;
    uint who = vKind.y >> 1, f = fitOf(vKind.y);
    bool sound = vBody.x > 0.5;
    vec3 here = fr.camPos.xyz + ray * s, off = here - (fr.camPos.xyz - turnBack(vEye.xyz) * vCell.w), q = vCell.xyz + turnedBack(f, off);
    float d2 = dot(off, off), reach = vCell.w * (sound ? CELL_REACH : 1.2), below = 1.0;
    // The face as a flat map: the crust's paint, laid out on it.
    vec3 flat_ = normalize(vec3(q.xy, 0.55 * fr.world[who].x));
    vec4 map = paintAt(flat_, max(levelOf(flat_), 0.0));
    if (d2 > reach * reach) discard;
    if (sound) {
        float far = length(q);
        amp = iron ? 0.0 : edge;
        middle = vec3(0.0);
        torn = 0.0;
        below = (groundAt(q, 0.0) - far) / fr.world[who].x;
        if (below < 0.0) discard;
        if (!iron && far < fr.world[who].y) d2 += reach * reach;  // rock in the core only shows where no iron is
    }
    gl_FragDepth = fr.range.x / max(s * dot(ray, fr.camForward.xyz) + d2, fr.range.x);

    float day = max(fr.sun.z, 0.0), grain = 0.88 + 0.24 * map.r;
    vec3 c;
    if (fr.mode.x == VIEW_THERMAL) {
        float kelvin = vOwn.x * (0.97 + 0.06 * map.r);
        if (!iron) kelvin *= mix(0.42, 1.0, smoothstep(0.0, 0.03, below));  // the crust has cooled
        vec4 g = sampleRamp(iron ? RAMP_IRON : RAMP_BLACKBODY, kelvin / RAMP_MAX_KELVIN);
        vec3 glow = g.rgb * g.w * grain + vShock.rgb, rock = iron ? vec3(0.050, 0.075, 0.090) : (theia ? vec3(0.20, 0.115, 0.07) : vec3(0.16, 0.135, 0.115)) * rockTint();
        glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));
        c = glow + rock * grain * (fr.light.y + 0.5 * fr.light.x * day);
    } else {
        c = (painted() ? 1.4 * unpackPaint(vOwn.y) : vOwn.rgb) * (0.62 + 0.40 * day) * grain;
    }
    outColor = vec4(c * vOwn.w, 1.0);
    outGlow = vec4(max(outColor.rgb, vec3(1e-3)), 1.0);
}

#endif

void main() {
#ifdef FOUND
    if (texelFetch(frontTex, ivec2(gl_FragCoord.xy), 0).r != vKind.x + 1u) discard;
#endif
    iron = (vKind.y & 1u) != 0u;
    standOn(vKind.y >> 1);
    edge = iron ? fr.world[vKind.y >> 1].y : fr.world[vKind.y >> 1].x;
#ifndef FOUND
    if (vCell.w > 0.0) {
        cellFace();
        return;
    }
#endif
    float free = vShock.w, thermal = filmed() ? 1.0 : 0.0;
    // Below 2155 K rock is solid without pressure on it. Hotter, it still takes a while until the last lumps have gone.
    float molten = thermal * smoothstep(2155.0, 3800.0, vOwn.x);
    float best, vary;
    vec3 n, at;
    if (!nearestRock(vWay, vEye.xyz, hashId(vKind.x), free > 0.5 && vBody.w > 2.5 ? 4 : 1, molten, best, vary, n, at)) discard;
    float depth = fr.range.x / max(best * vEye.w, fr.range.x);
#ifndef FOUND
    gl_FragDepth = depth;
#endif

    // Plates, cracks and knobs all around, as on a small world of its own.
    float lod = max(log2(float(textureSize(earthPaint, 0).x) * (theia ? 0.5 : 1.0) / (1.5 * vBody.w)), 0.0);
    vec4 map = paintAt(at, lod);
    vec3 lean = slopesAt(at, lod).xyz, ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);
    n = turnBack(normalize(n + (lean - n * dot(lean, n)) * mix(0.9, 0.3, molten)));
    float facing = max(-dot(n, ray), 0.0);

    float day = max(dot(n, fr.sun.xyz), 0.0) * mix(1.0, smoothstep(-0.25, 0.45, dot(vBody.xyz, fr.sun.xyz)), vLamps.w);
    if ((fr.mode.y & LOOK_SUN) != 0u && day > 0.0) {
        vec3 p = fr.camPos.xyz + ray * (best * vEye.w / dot(ray, fr.camForward.xyz));
        for (uint who = 0u; who < fr.worlds.x; ++who) day *= shadeOf(who, p);
    }
    vec3 c;
    if (thermal > 0.0) {
        // Domes that rise out of a sea of lava steeper than its net can follow lose their heat as it does, see sea.frag.
        bool dome = fr.sea.x > 0.0 && !iron && free < 0.5;
        float kelvin = (dome ? vOwn.x / sqrt(1.0 + vOwn.x * vOwn.x / (3700.0 * 3700.0)) : vOwn.x) * (0.86 + 0.28 * vary);
        vec3 rock = iron ? vec3(0.050, 0.075, 0.090) : (theia ? mix(vec3(0.055, 0.030, 0.020), vec3(0.30, 0.18, 0.105), map.r) : mix(vec3(0.030, 0.027, 0.027), vec3(0.24, 0.20, 0.165), map.r)) * rockTint();
        // It cools from the outside: plates form on it, and in the cracks between them it goes on glowing.
        float plates = 1.0 - smoothstep(dome ? 2900.0 : 2100.0, 4600.0, dome ? vOwn.x : kelvin);
        float seam = max(smoothstep(0.10, 0.55, map.g * map.g), 0.85 * smoothstep(0.40, 0.95, map.a));
        float skin = kelvin * mix(1.0, mix(0.50, 1.12, seam), plates) * (0.88 + 0.24 * map.r);
        vec4 g = sampleRamp(iron ? RAMP_IRON : RAMP_BLACKBODY, (iron ? kelvin : skin) / RAMP_MAX_KELVIN);
        vec3 glow = g.rgb * g.w * (iron ? 0.7 + 0.6 * map.r : 1.0);
        if (painted()) dye(unpackPaint(vOwn.y), rock, glow);
        glow += vShock.rgb;
        glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));
        c = glow * (0.34 + 0.78 * facing * facing) + rock * (fr.light.y + fr.light.x * day + vLamps.rgb);
        c = overCore(c, map, free, depth);
    } else {
        c = vOwn.rgb * (0.34 + 0.72 * day) * (0.80 + 0.40 * map.r);
        c = overCore(c, map, 1.0, depth);
    }
    // Contact shading: the part of a lump that points into its body lies in the gap between neighbors.
    c *= mix(1.0, smoothstep(-0.25, 0.85, dot(n, vBody.xyz)), 0.6 * vLamps.w);
    outColor = vec4(c * vOwn.w, 1.0);
    outGlow = vec4(max(outColor.rgb, vec3(1e-3)), 1.0);
}

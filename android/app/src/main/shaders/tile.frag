#version 460
// A piece of a planet, see tile.vert: where the ray through this pixel meets the mountains and canyons on it, what lies
// there, and the light that falls on it.
#include "particle.glsl"
#include "light.glsl"
#include "world.glsl"
#include "air.glsl"
#include "relief.glsl"
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };
#include "look.glsl"
layout(set = 1, binding = 0) uniform samplerCube earthPaint;  // see world_relief.comp
layout(set = 1, binding = 1) uniform samplerCube earthSlopes;
layout(set = 1, binding = 2) uniform samplerCube theiaPaint;
layout(set = 1, binding = 3) uniform samplerCube theiaSlopes;
layout(set = 2, binding = 0) uniform sampler2D coreTex;       // the iron core, drawn before the rock
layout(set = 2, binding = 1) uniform sampler2D coreDepthTex;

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

bool theia;
float amp;    // how high the ground of this piece goes, for a height of 1
float knobs;  // and how far a lump is from round
vec3 middle_;
vec4 paintAt(vec3 q, float lod) { return theia ? textureLod(theiaPaint, q, lod) : textureLod(earthPaint, q, lod); }
// A lump has plates, cracks and knobs all around, as a small world of its own, each another side up.
vec3 tumbled(vec3 v, float to) { return v + 2.0 * cross(vTumble.xyz, cross(vTumble.xyz, v) + to * vTumble.w * v); }
// Of the ground below or above a point: how far out it lies from the center of the ball that the piece is part of.
float groundAt(vec3 r, vec2 lod) {
    float g = vEye.w;
    if (amp > 0.0) g += amp * mix(RELIEF_LOW, RELIEF_HIGH, paintAt(middle_ + r, lod.x).b);
    if (knobs > 0.0) g += knobs * (paintAt(tumbled(r, 1.0), lod.y).b - 0.8);
    return g;
}

void main() {
    uint kind = uint(vBody.w + 0.5), who = kind >> 1, f = fitOf(kind);
    bool iron = (kind & 1u) != 0u;
    theia = who == 1u;
    float broken = vForm.z, edge = iron ? fr.world[who].y : fr.world[who].x;
    amp = iron ? 0.0 : edge * (1.0 - broken);
    float across_ = 2.0 * vForm.w / (fr.camPos.w * fr.target.y);  // of a pixel
    knobs = 0.75 * vEye.w * broken * smoothstep(2.5, 6.0, vEye.w / across_);
    middle_ = vAxis.xyz * vAxis.w;

    // The point of the ray that comes nearest to the center, and from there back to the height of the highest mountain.
    float a = dot(vWay, vWay), along = -dot(vEye.xyz, vWay) / a;
    vec3 nearest = vEye.xyz + vWay * along;
    float past = dot(nearest, nearest), outer = vEye.w + amp * RELIEF_HIGH + 0.1 * knobs;
    float half_ = sqrt(max(outer * outer - past, 0.0) / a), t = along - half_;
    vec3 r = vEye.xyz + vWay * t, own = middle_ + r - vAxis.xyz * vForm.x;
    vec3 across = fwidth(r);
    if (past >= outer * outer || dot(own, own) > vForm.y * vForm.y) discard;

    float size = float(textureSize(earthPaint, 0).x) * (theia ? 0.5 : 1.0);
    float finest = log2(max(across.x, max(across.y, across.z)) * size / 1.5708) - 0.5;
    vec2 lod = max(finest - log2(vec2(edge, vEye.w)), 0.0);
    if (amp > 0.0 || knobs > 0.0) {
        float inner = vEye.w + amp * RELIEF_LOW - 0.7 * knobs, dip = inner * inner - past;
        float end = dip > 0.0 ? along - sqrt(dip / a) : along + half_, was = 0.0, from = t;
        int steps = int(mix(24.0, 7.0, clamp(sqrt(max(outer * outer - past, 0.0)) / outer * 1.4, 0.0, 1.0)));
        bool hit = false;
        for (int k = 1; k <= steps; ++k) {
            float next = mix(from, end, float(k) / float(steps));
            vec3 to = vEye.xyz + vWay * next;
            float above = length(to) - groundAt(to, lod);
            if (above <= 0.0) {
                float back = was / max(was - above, 1e-6), step_ = (end - from) / float(steps);
                float lo = next - step_, hi = next;
                t = mix(lo, hi, back);
                vec3 mid = vEye.xyz + vWay * t;
                float miss = length(mid) - groundAt(mid, lod);
                if (miss > 0.0) t = mix(t, hi, miss / max(miss - above, 1e-6));
                else t = mix(lo, t, was / max(was - miss, 1e-6));
                hit = true;
                break;
            }
            was = above;
        }
        if (!hit) discard;
        r = vEye.xyz + vWay * t;
    }
    vec3 q = middle_ + r;
    gl_FragDepth = fr.range.x / max(t * vForm.w, fr.range.x);

    vec4 map = paintAt(q, lod.x), around = paintAt(q, lod.x + 3.5);
    vec4 slope = theia ? textureLod(theiaSlopes, q, lod.x) : textureLod(earthSlopes, q, lod.x);
    vec3 lean = slope.xyz * 2.0 - 1.0;

    // The crust is thin: a piece that comes loose shows on its other side the rock that was below.
    float below = smoothstep(0.35, 1.25, (edge - length(q)) / fr.world[who].z - 0.05 * edge / fr.world[who].z * (1.0 - broken));
    vec3 plain = normalize(r);
    lean *= iron ? 0.0 : 1.0 - below;
    vec4 lump = vec4(0.5, 0.0, 0.5, 0.0);
    if (broken > 0.0 || below > 0.0) {
        vec3 side = tumbled(plain, 1.0);
        lump = paintAt(side, lod.y);
        vec3 l = (theia ? textureLod(theiaSlopes, side, lod.y) : textureLod(earthSlopes, side, lod.y)).xyz * 2.0 - 1.0;
        lean += tumbled(l, -1.0) * max(below, broken) * (iron ? 0.4 : 0.8);
    }
    vec3 n = normalize(squareTo(f, normalize(plain + lean)));
    vec3 flat_ = normalize(mix(normalize(squareTo(f, plain)), vBody.xyz, broken * vLamps.w));
    vec3 ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);
    float facing = max(-dot(n, ray), 0.0), round_ = max(-dot(normalize(squareTo(f, plain)), ray), 0.0);

    // The sun, and what stands in its way: mountains, the other planet, the air.
    float up = dot(flat_, fr.sun.xyz), day = max(dot(n, fr.sun.xyz), 0.0) * smoothstep(-0.08, 0.10, up);
    if (day > 0.0 && (amp > 0.0 || knobs > 0.0)) {
        vec3 way = turnedBack(f, fr.sun.xyz);
        way /= length(way);
        float rise = max(dot(plain, way), 0.02), far = min((outer - length(r)) / rise, 0.30 * edge), open_ = 1.0;
        const int LOOKS = 7;
        for (int k = 1; k <= LOOKS; ++k) {
            float s = float(k) / float(LOOKS), d = far * s * s;
            vec3 to = r + way * (d + 0.002 * edge);
            open_ = min(open_, (length(to) - groundAt(to, lod + 0.5 * s)) / (0.06 * d + 0.0008 * edge) + 0.5);
        }
        day *= smoothstep(0.0, 1.0, open_);
    }
    vec3 sun = vec3(fr.light.x * day);
    if ((fr.mode.y & LOOK_SUN) != 0u && day > 0.0) {
        vec3 p = fr.camPos.xyz + ray * (t * vForm.w / dot(ray, fr.camForward.xyz));
        sun *= otherShade(who, p) * mix(sunThrough(who, up), vec3(1.0), broken);
    }
    float sunk = max(around.b - map.b, 0.0) * (RELIEF_HIGH - RELIEF_LOW), sky = 1.0 / (1.0 + 90.0 * sunk);
    vec3 even = vec3(fr.light.y * (iron ? 1.0 : sky));

    vec3 c;
    if (fr.mode.x == VIEW_THERMAL) {
        float kelvin = vOwn.x;
        vec3 rock, glow;
        if (iron) {
            rock = vec3(0.050, 0.075, 0.090);
            vec4 g = sampleRamp(RAMP_IRON, kelvin / RAMP_MAX_KELVIN);
            glow = g.rgb * g.w * mix(1.0, 0.7 + 0.6 * lump.r, broken);
        } else {
            float hurt = vOwn.y, heat = map.g * map.g, lava = smoothstep(0.42, 0.56, heat);
            heat = max(heat, 0.9 * smoothstep(1.02 - 0.95 * hurt, 1.12 - 0.70 * hurt, map.a));  // what the blow cracks open
            float melted = max(below, smoothstep(2300.0, 3800.0, kelvin)), open_ = mix(heat, 1.0, melted);
            // Under the crust it is as hot as the simulation says. On top it has cooled. Lava has a skin of its own that
            // tears along the middle of a flow and between the plates that drift on a lake.
            float fresh = smoothstep(0.5, 1.0, heat), torn = mix(1.0, max(map.a, 0.9 * fresh * fresh), lava);
            float deep = mix(560.0, kelvin * mix(0.85, 1.55, fresh * torn), smoothstep(0.0, 0.55, heat));
            // What was torn open cools from the outside too: plates form on it, and between them it goes on glowing.
            float plates = 1.0 - smoothstep(2100.0, 4200.0, kelvin), seam = max(smoothstep(0.10, 0.55, lump.g * lump.g), 0.8 * smoothstep(0.45, 0.95, lump.a));
            float inside = kelvin * mix(1.0, mix(0.52, 1.12, seam), plates) * (0.90 + 0.20 * lump.r);
            vec4 g = sampleRamp(RAMP_BLACKBODY, mix(deep, inside, melted) / RAMP_MAX_KELVIN);
            glow = g.rgb * g.w * mix(smoothstep(0.05, 0.55, heat) * mix(0.22, 1.0, torn) * mix(0.7, 2.6, fresh), 1.0, melted);
            rock = theia ? mix(vec3(0.055, 0.030, 0.020), vec3(0.34, 0.20, 0.115), map.r) : mix(vec3(0.030, 0.027, 0.027), vec3(0.27, 0.225, 0.185), map.r);
            rock *= mix(vec3(0.86, 0.98, 1.12), vec3(1.18, 0.98, 0.80), slope.a);
            rock = mix(rock, vec3(0.105, 0.075, 0.058) * (0.5 + 1.1 * lump.r), melted);
            // Lava lights up the walls that it runs between.
            glow += rock * vec3(1.0, 0.30, 0.06) * (6.0 * around.g * around.g * (1.0 - melted));
        }
        glow += vShock;
        glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));
        if (iron) glow *= mix(0.10 + 1.25 * pow(facing, 2.6), 0.30 + 0.80 * facing * facing, broken);
        c = glow * mix(1.0, 0.30 + 0.80 * facing * facing, iron ? 0.0 : broken) + rock * (even + sun + vLamps.rgb);
        if (!iron && fr.quality.w > 0.0) {  // the core shines through
            float core = texelFetch(coreDepthTex, ivec2(gl_FragCoord.xy), 0).r;
            if (core > 0.0 && core < gl_FragDepth) {
                float cover = fr.range.x / core - fr.range.x / gl_FragDepth, thick = max(edge - fr.world[who].y, 0.05);
                float closed = min(2.6 * exp(-1.55 * cover / thick), 1.0) * mix(1.0, 0.55, map.r) * (1.0 - 0.9 * smoothstep(0.05, 0.45, map.g * map.g));
                float loose = max(broken, smoothstep(2300.0, 3800.0, kelvin));
                c = mix(c, texelFetch(coreTex, ivec2(gl_FragCoord.xy), 0).rgb, fr.quality.w * mix(closed, exp(-0.35 * cover), loose));
            }
        }
    } else {
        c = vOwn.rgb * (0.34 + 0.72 * day) * mix(1.0, 0.75 + 0.5 * map.r, 1.0 - below) * mix(1.0, sky, 0.6);
        if (!iron && fr.quality.w > 0.0) {
            float core = texelFetch(coreDepthTex, ivec2(gl_FragCoord.xy), 0).r;
            if (core > 0.0 && core < gl_FragDepth)
                c = mix(c, texelFetch(coreTex, ivec2(gl_FragCoord.xy), 0).rgb, fr.quality.w * exp(-0.35 * (fr.range.x / core - fr.range.x / gl_FragDepth)));
        }
    }
    // Contact shading: the part of a lump that points into its body lies in the gap between neighbors.
    c *= mix(1.0, smoothstep(-0.25, 0.85, dot(n, vBody.xyz)), 0.72 * vLamps.w * broken);
    outColor = vec4(c * vOwn.w, 1.0);
    outGlow = outColor;
}

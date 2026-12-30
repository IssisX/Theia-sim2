// The ground of a planet, for its closed skin (net.frag) and for the pieces that it breaks into (tile.frag): where a ray
// meets the mountains and canyons on it, how the sun gets there, and what lies there. All places are at home, on the
// round planet. Needs particle.glsl, world.glsl.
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
#if !defined(LAND_BEFORE_FRAME) && !defined(AS_DEEP_AS_DRAWN)
layout(depth_less) out float gl_FragDepth;                    // the ground is never nearer than the frame that is drawn
#endif

uint whose;    // planet
bool theia;    // whether it wears the second of the two surfaces that there are
bool iron;
void standOn(uint who) { whose = who; theia = (who & 1u) != 0u; }
float edge;    // radius of the layer
vec3 middle;   // of the ball that the ground lies on
float amp;     // how high the ground goes, for a height of 1
float torn;    // how far cracks have opened, 0 to 1
vec3 dyed;     // the color that a data view gives the rock, see painted()
// That of whole crust: made of its own planet, and solid until it melts.
vec3 crustPaint(uint kind, float kelvin) {
    return fr.mode.x == VIEW_MATERIAL ? fr.materialColor[kind].rgb : mix(fr.phaseColor[0].rgb, fr.phaseColor[1].rgb, smoothstep(2000.0, 2300.0, kelvin));
}

// Every other planet wears the same surface, but each has another side of it up, so that no two look alike from anywhere.
vec3 mapWay(vec3 q) { return whose < 2u ? q : whose < 4u ? q.yzx : whose < 6u ? q.zxy : -q.zxy; }
vec3 wayBack(vec3 q) { return whose < 2u ? q : whose < 4u ? q.zxy : whose < 6u ? q.yzx : -q.yzx; }
// And its rock is of another color.
vec3 rockTint() {
    return whose < 2u ? vec3(1.0) : whose == 2u ? vec3(1.12, 1.04, 0.72) : whose == 3u ? vec3(0.72, 0.98, 1.30) : whose == 4u ? vec3(0.78, 1.00, 1.18) :
           whose == 5u ? vec3(0.95, 1.22, 0.95) : whose == 6u ? vec3(1.30, 0.86, 0.70) : vec3(0.70, 0.78, 0.95);
}

// Tone, root of the heat, height, where it cracks next.
vec4 paintAt(vec3 q, float lod) { q = mapWay(q); return theia ? textureLod(theiaPaint, q, lod) : textureLod(earthPaint, q, lod); }
// How the ground leans there, from -1 to 1, and its hue.
vec4 slopesAt(vec3 q, float lod) {
    q = mapWay(q);
    vec4 s = theia ? textureLod(theiaSlopes, q, lod) : textureLod(earthSlopes, q, lod);
    return vec4(wayBack(s.xyz * 2.0 - 1.0), s.a);
}

// How open a crack is that a blow has opened, from the middle of where it could crack next.
float crackAt(float next) { return smoothstep(1.02 - 0.72 * torn, 1.14 - 0.50 * torn, next); }
const float CRACK_DEPTH = 0.016;
// How far from the center of the ball the ground is, below or above a point.
float groundAt(vec3 r, float lod) {
    vec4 map = paintAt(middle + r, lod);
    return edge + amp * (mix(RELIEF_LOW, RELIEF_HIGH, map.b) - CRACK_DEPTH * crackAt(map.a));
}

// Which level of the maps fits the size of a pixel there.
float levelOf(vec3 r) {
    vec3 across = fwidth(r);
    float size = float(textureSize(earthPaint, 0).x) * (theia ? 0.5 : 1.0);
    return max(log2(max(max(across.x, max(across.y, across.z)) * size / (1.5708 * edge), 1e-6)) - 0.5, 0.0);
}

// Follows the ray `eye + t way` from `t` down to the ground. `past`: how close it comes to the center, squared, at `along`.
bool findGround(vec3 eye, vec3 way, float along, float past, float outer, float lod, inout float t) {
    // A little below the deepest crack in the deepest canyon, or a ray could slip through its floor.
    float a = dot(way, way), inner = edge + amp * (RELIEF_LOW - 0.0005 - CRACK_DEPTH * crackAt(1.0)), dip = inner * inner - past;
    float half_ = sqrt(max(outer * outer - past, 0.0) / a), end = dip > 0.0 ? along - sqrt(dip / a) : along + half_;
    float was = 0.0, from = t;
    int steps = int(mix(24.0, 7.0, clamp(sqrt(max(outer * outer - past, 0.0)) / outer * 1.4, 0.0, 1.0)));
    for (int k = 1; k <= steps; ++k) {
        float next = mix(from, end, float(k) / float(steps));
        vec3 to = eye + way * next;
        float above = length(to) - groundAt(to, lod);
        if (above <= 0.0) {
            float lo = next - (end - from) / float(steps), hi = next;
            t = mix(lo, hi, was / max(was - above, 1e-6));
            vec3 mid = eye + way * t;
            float miss = length(mid) - groundAt(mid, lod);
            t = miss > 0.0 ? mix(t, hi, miss / max(miss - above, 1e-6)) : mix(lo, t, was / max(was - miss, 1e-6));
            return true;
        }
        was = above;
    }
    return false;
}

// Share of the sun that mountains leave for a point on the ground. `way`: to the sun, 1 long.
float openTo(vec3 way, vec3 r, float outer, float lod) {
    float far = min((outer - length(r)) / max(dot(r, way) / length(r), 0.02), 0.30 * edge), open_ = 1.0;
    const int LOOKS = 7;
    for (int k = 1; k <= LOOKS; ++k) {
        float s = float(k) / float(LOOKS), d = far * s * s;
        vec3 to = r + way * (d + 0.002 * edge);
        open_ = min(open_, (length(to) - groundAt(to, lod + 0.5 * s)) / (0.06 * d + 0.0008 * edge) + 0.5);
    }
    return smoothstep(0.0, 1.0, open_);
}

// What the ground glows with and how much light it gives back, in thermal view. `fire`: lava around, `melted`: how far
// it is from having a crust at all.
void groundLook(vec4 map, float hue, float fire, float kelvin, float melted, out vec3 rock, out vec3 glow) {
    float heat = map.g * map.g, lava = smoothstep(0.42, 0.56, heat), cracked = crackAt(map.a) * (1.0 - lava);
    heat = max(heat, cracked * (0.30 + 0.62 * map.a * map.a));
    // Under the crust it is as hot as the simulation says. On top it has cooled. Lava has a skin of its own that tears
    // along the middle of a flow and between the plates that drift on a lake.
    float fresh = smoothstep(0.5, 1.0, heat), open_ = mix(1.0, max(map.a, 0.9 * fresh * fresh), lava);
    float deep = mix(560.0, kelvin * mix(0.85, 1.55, fresh * open_), smoothstep(0.0, 0.55, heat));
    vec4 g = sampleRamp(RAMP_BLACKBODY, mix(deep, kelvin * (0.90 + 0.20 * map.r), melted) / RAMP_MAX_KELVIN);
    glow = g.rgb * g.w * mix(smoothstep(0.05, 0.55, heat) * mix(0.22, 1.0, open_) * mix(0.7, 2.6, fresh), 1.0, melted);
    rock = theia ? mix(vec3(0.055, 0.030, 0.020), vec3(0.34, 0.20, 0.115), map.r) : mix(vec3(0.030, 0.027, 0.027), vec3(0.27, 0.225, 0.185), map.r);
    rock *= mix(vec3(0.86, 0.98, 1.12), vec3(1.18, 0.98, 0.80), hue) * rockTint();
    rock = mix(rock, vec3(0.105, 0.075, 0.058) * (0.5 + 1.1 * map.r), melted);
    // Lava lights up the walls that it runs between.
    glow += rock * vec3(1.0, 0.30, 0.06) * (4.0 * fire * fire * (1.0 - melted) * fr.light.w);
}

// The core shines through the rock in front of it. `closed`: how much rock of a whole planet lets through, by its look.
vec3 overCore(vec3 c, vec4 map, float loose, float depth) {
    if (iron || fr.quality.w <= 0.0) return c;
    float core = texelFetch(coreDepthTex, ivec2(gl_FragCoord.xy), 0).r;
    if (core <= 0.0 || core >= depth) return c;
    float cover = fr.range.x / core - fr.range.x / depth, through = exp(-0.35 * cover);
    if (filmed()) {
        float thick = max(edge - fr.world[whose].y, 0.05);
        float closed = min(2.6 * exp(-1.55 * cover / thick), 1.0) * mix(1.0, 0.55, map.r) * (1.0 - 0.9 * smoothstep(0.05, 0.45, map.g * map.g));
        through = mix(closed, through, loose);
    }
    return mix(c, texelFetch(coreTex, ivec2(gl_FragCoord.xy), 0).rgb, fr.quality.w * through);
}

// All of it in its light. `here`: the place, `n`: which way it leans, `flat_`: without mountains, `open_`: share of the sun
// that they leave, `own`: Kelvin and that as a share of what it was at home, or the paint of a data view, `below`: how far
// it is under the crust, `shine`: light of a shock in it, `lamps`: of hot matter around. In painted(): `dyed` as well.
vec3 groundLight(uint who, vec3 here, vec3 ray, vec3 n, vec3 flat_, vec4 map, vec4 around, float hue, float open_, vec4 own, float below, vec3 shine, vec3 lamps, float depth) {
    float up = dot(flat_, fr.sun.xyz), day = max(dot(n, fr.sun.xyz), 0.0) * smoothstep(-0.08, 0.10, up) * open_;
    float sunk = max(around.b - map.b, 0.0) * (RELIEF_HIGH - RELIEF_LOW), sky = iron ? 1.0 : 1.0 / (1.0 + 90.0 * sunk);
    if (!filmed())
        return overCore(own.rgb * (0.34 + 0.72 * day) * (0.75 + 0.5 * map.r) * mix(1.0, sky, 0.6), map, 1.0, depth);
    vec3 sun = vec3(fr.light.x * day);
    if ((fr.mode.y & LOOK_SUN) != 0u && day > 0.0) sun *= otherShade(who, here) * sunThrough(who, up);
    float melted = max(below, smoothstep(2300.0, 3800.0, own.x));
    vec3 rock = vec3(0.050, 0.075, 0.090), glow;
    if (iron) {
        vec4 g = sampleRamp(RAMP_IRON, own.x / RAMP_MAX_KELVIN);
        glow = g.rgb * g.w;
    } else groundLook(map, hue, around.g, own.x, melted, rock, glow);
    if (painted()) dye(dyed, rock, glow);
    glow += shine;
    glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));
    if (iron) glow *= 0.10 + 1.25 * pow(max(-dot(n, ray), 0.0), 2.6);
    vec3 over = vec3(fr.light.y * sky);
    if (who == 0u && grounded()) {  // for somebody who stands there the sky is bright, and gets into canyons too
        over += airColor(0u) * (0.30 * fr.groundLook.y * airOf(0u) * smoothstep(-0.12, 0.30, up) / (1.0 + 16.0 * sunk));
        rock *= mix(vec3(1.0), vec3(0.72, 0.66, 0.60), fr.groundLook.y);
        glow *= 1.0 + 0.8 * fr.groundLook.y;
    }
    return overCore(glow + rock * (over + sun + lamps), map, melted, depth);
}

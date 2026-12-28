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

bool theia, iron;
float edge;    // radius of the layer
float ball;    // of the ball that the ground lies on, and where its center is
vec3 middle;
float amp;     // how high the ground goes, for a height of 1
float torn;    // how far cracks have opened, 0 to 1
float knobs;   // how far a lump is from round, and how it lies: a unit quaternion
vec4 tumble;

vec4 paintAt(vec3 q, float lod) { return theia ? textureLod(theiaPaint, q, lod) : textureLod(earthPaint, q, lod); }
vec4 slopesAt(vec3 q, float lod) { return theia ? textureLod(theiaSlopes, q, lod) : textureLod(earthSlopes, q, lod); }
// A lump has plates, cracks and knobs all around, as a small world of its own, each another side up.
vec3 tumbled(vec3 v, float to) { return v + 2.0 * cross(tumble.xyz, cross(tumble.xyz, v) + to * tumble.w * v); }

// How open a crack is that a blow has opened, from the middle of where it could crack next.
float crackAt(float next) { return smoothstep(1.02 - 0.95 * torn, 1.14 - 0.72 * torn, next); }
// How far from the center of the ball the ground is, below or above a point.
float groundAt(vec3 r, vec2 lod) {
    float g = ball;
    if (amp > 0.0) {
        vec4 map = paintAt(middle + r, lod.x);
        g += amp * (mix(RELIEF_LOW, RELIEF_HIGH, map.b) - 0.016 * crackAt(map.a));
    }
    if (knobs > 0.0) g += knobs * (paintAt(tumbled(r, 1.0), lod.y).b - 0.8);
    return g;
}

// Which level of the maps fits the size of a pixel there.
vec2 levelOf(vec3 r) {
    vec3 across = fwidth(r);
    float size = float(textureSize(earthPaint, 0).x) * (theia ? 0.5 : 1.0);
    return max(log2(max(across.x, max(across.y, across.z)) * size / 1.5708) - 0.5 - log2(vec2(edge, ball)), 0.0);
}

// Follows the ray `eye + t way` from `t` down to the ground. `past`: how close it comes to the center, squared, at `along`.
bool findGround(vec3 eye, vec3 way, float along, float past, float outer, vec2 lod, inout float t) {
    float a = dot(way, way), inner = ball + amp * (RELIEF_LOW - 0.016 * torn) - 0.7 * knobs, dip = inner * inner - past;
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
float openTo(vec3 way, vec3 r, float outer, vec2 lod) {
    float far = min((outer - length(r)) / max(dot(r, way) / length(r), 0.02), 0.30 * edge), open_ = 1.0;
    const int LOOKS = 7;
    for (int k = 1; k <= LOOKS; ++k) {
        float s = float(k) / float(LOOKS), d = far * s * s;
        vec3 to = r + way * (d + 0.002 * edge);
        open_ = min(open_, (length(to) - groundAt(to, lod + 0.5 * s)) / (0.06 * d + 0.0008 * edge) + 0.5);
    }
    return smoothstep(0.0, 1.0, open_);
}

// What the ground glows with and how much light it gives back, in thermal view. `melted`: how far it is from having a
// crust at all, `inside`: Kelvin of what has none.
void groundLook(vec4 map, float hue, float fire, float kelvin, float melted, float inside, vec3 molten, out vec3 rock, out vec3 glow) {
    float heat = map.g * map.g, lava = smoothstep(0.42, 0.56, heat), cracked = crackAt(map.a) * (1.0 - lava);
    heat = max(heat, 0.92 * cracked);
    // Under the crust it is as hot as the simulation says. On top it has cooled. Lava has a skin of its own that tears
    // along the middle of a flow and between the plates that drift on a lake.
    float fresh = smoothstep(0.5, 1.0, heat), open_ = mix(1.0, max(map.a, 0.9 * fresh * fresh), lava);
    float deep = mix(560.0, kelvin * mix(0.85, 1.55, fresh * open_), smoothstep(0.0, 0.55, heat));
    vec4 g = sampleRamp(RAMP_BLACKBODY, mix(deep, inside, melted) / RAMP_MAX_KELVIN);
    glow = g.rgb * g.w * mix(smoothstep(0.05, 0.55, heat) * mix(0.22, 1.0, open_) * mix(0.7, 2.6, fresh), 1.0, melted);
    rock = theia ? mix(vec3(0.055, 0.030, 0.020), vec3(0.34, 0.20, 0.115), map.r) : mix(vec3(0.030, 0.027, 0.027), vec3(0.27, 0.225, 0.185), map.r);
    rock *= mix(vec3(0.86, 0.98, 1.12), vec3(1.18, 0.98, 0.80), hue);
    rock = mix(rock, molten, melted);
    // Lava lights up the walls that it runs between.
    glow += rock * vec3(1.0, 0.30, 0.06) * (6.0 * fire * fire * (1.0 - melted));
}

// The core shines through the rock in front of it. `closed`: how much rock of a whole planet lets through, by its look.
vec3 overCore(vec3 c, vec4 map, float loose, float depth) {
    if (iron || fr.quality.w <= 0.0) return c;
    float core = texelFetch(coreDepthTex, ivec2(gl_FragCoord.xy), 0).r;
    if (core <= 0.0 || core >= depth) return c;
    float cover = fr.range.x / core - fr.range.x / depth, through = exp(-0.35 * cover);
    if (fr.mode.x == VIEW_THERMAL) {
        float thick = max(edge - fr.world[theia ? 1 : 0].y, 0.05);
        float closed = min(2.6 * exp(-1.55 * cover / thick), 1.0) * mix(1.0, 0.55, map.r) * (1.0 - 0.9 * smoothstep(0.05, 0.45, map.g * map.g));
        through = mix(closed, through, loose);
    }
    return mix(c, texelFetch(coreTex, ivec2(gl_FragCoord.xy), 0).rgb, fr.quality.w * through);
}

#version 460
// The land around an eye that stands on Earth, see land.vert: where the ray from the eye meets it, what lies there, and
// the light on it. The maps of the planet are too coarse this close, so the same land lies in them again, much smaller.
#define LAND_BEFORE_FRAME
#include "particle.glsl"
#include "light.glsl"
#include "front.glsl"
#include "world.glsl"
#include "crust.glsl"
#include "shock.glsl"
#define NET_BINDING 9
#define KNOT_BINDING 10
#define CORNER_BINDING 11
#include "net.glsl"

layout(location = 0) in vec3 vHome;
layout(location = 1) flat in vec3 vEye;
layout(location = 2) in vec4 vWay;
layout(location = 3) in mat3 vOut;
layout(location = 6) flat in uint vHigh;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;

const float FINE = 14.0, FINE_HIGH = 0.8;  // how much smaller, and how high for its size
const float HEADROOM = 0.011;              // that the land leaves for the eye

float dot_, clear_;  // the angle of a pixel; how high the land under the eye may be

// A place in the small copies of the land that lie in it again, `times` smaller: which way to look in the maps. They are
// laid out on the sides of a box, mirrored again and again so that they have no seams. A wall runs through them at the pace
// that it rises, `up`, or what lies there would be drawn out along it.
vec3 copyAt(vec3 q, float up, float times) {
    vec3 a = abs(q);
    vec2 t = a.x >= a.y && a.x >= a.z ? q.yz / a.x : a.y >= a.z ? q.zx / a.y : q.xy / a.z;
    t = 0.97 * (1.0 - abs(mod((t + up) * times, 4.0) - 2.0));
    return vec3(max(t.x, t.y), min(t.x, t.y), 1.0);
}

float texels() { return float(textureSize(earthPaint, 0).x) / (1.5708 * edge); }

// How far from the center the land is there. `s`: how far the eye is.
float landAt(vec3 r, float s) {
    float lod = log2(max(s * dot_ * texels(), 1.0)), fine = log2(max(s * dot_ * texels() * FINE, 1.0));
    vec4 map = paintAt(r, lod);
    float plain = mix(RELIEF_LOW, RELIEF_HIGH, map.b), high = plain - CRACK_DEPTH * crackAt(map.a);
    if (fine < 6.0)
        high += (paintAt(copyAt(r, plain, FINE), fine).b - 0.5) * ((RELIEF_HIGH - RELIEF_LOW) * FINE_HIGH / FINE) * (1.0 - smoothstep(4.0, 6.0, fine));
    return edge * (1.0 + min(high, clear_ + 0.8 * s));
}
float aboveLand(vec3 p, float s) { return length(p) - landAt(p, s); }

// Follows the ray down to the land.
bool findLand(vec3 way, float from, float to, bool sure, out float s) {
    float last = from, was = 1.0, back = from, before = 1.0;  // the two places before this one
    s = from + 0.004;
    for (int k = 0; k < 72; ++k) {
        float above = aboveLand(vEye + way * s, s);
        if (above <= 0.0) {
            for (int j = 0; j < 3; ++j) {
                float mid = mix(last, s, clamp(was / max(was - above, 1e-7), 0.1, 0.9)), here = aboveLand(vEye + way * mid, mid);
                if (here > 0.0) { last = mid; was = here; } else { s = mid; above = here; }
            }
            return true;
        }
        if (was < before && was < above && was < 0.5 * (s - last)) {  // it may have touched a crest that none of the three met
            float a = (last - back) * (was - above), b = (last - s) * (was - before);
            float crest = last - 0.5 * ((last - back) * a - (last - s) * b) / min(a - b, -1e-12);
            crest = clamp(crest, back, s);
            if (aboveLand(vEye + way * crest, crest) <= 0.0) { s = crest; return true; }
        }
        if (s >= to) return sure;
        back = last;
        before = was;
        last = s;
        was = above;
        s = min(s + max(0.7 * above, 0.010 * s + 3e-4), to);
    }
    return sure;
}

// Share of the sun that mountains leave.
float sunOn(vec3 way, vec3 r, float s) {
    float open_ = 1.0, far = 0.34 * edge;
    const int LOOKS = 12;
    for (int k = 1; k <= LOOKS; ++k) {
        float x = float(k) / float(LOOKS), d = far * x * x;
        vec3 to = r + way * d;
        float size = length(to);
        if (size > edge * (1.0 + RELIEF_HIGH)) break;
        open_ = min(open_, (size - landAt(to, max(s, 0.6 * d))) / (0.05 * d + 1e-4) + 0.5);
    }
    return smoothstep(0.0, 1.0, open_);
}

void main() {
    if ((vHigh == 1u) == gl_FrontFacing) discard;
    iron = false;
    standOn(0u);
    edge = fr.world[0].x;
    middle = vec3(0.0);
    amp = edge;
    bool hot = filmed();
    torn = hot ? smoothstep(1.02, 1.14, vWay.w) : 0.0;
    dot_ = 2.0 / (fr.camPos.w * fr.target.y);
    clear_ = length(vEye) / edge - 1.0 - HEADROOM;

    vec3 to = vHome - vEye;
    float far = length(to), low = edge * (1.0 + LAND_LOW), outer = edge * (1.0 + RELIEF_HIGH);
    vec3 way = to / far;
    float along = -dot(vEye, way), past = dot(vEye, vEye) - along * along, from = 0.0;
    if (vHigh == 1u && along > 0.0 && past < low * low - 0.004) discard;  // the low skin takes care of those
    if (dot(vEye, vEye) > outer * outer) {
        if (along <= 0.0 || past >= outer * outer) discard;
        from = along - sqrt(outer * outer - past);
    }
    float s;
    if (!findLand(way, from, far, vHigh == 0u, s)) discard;
    vec3 r = vEye + way * s, here = fr.camPos.xyz + vWay.xyz * (s / far);
    if (cutOpen() && aboveCut(here) > 0.0) discard;

    // What the net knows about this place.
    uvec4 part_ = fr.net[0];
    vec2 x;
    uint c = cellOf(normalize(r), part_, x);
    uvec4 at = part_.x + uvec4(corner[c], corner[c + 2u], corner[c + 1u], corner[c + 5u]);
    vec4 share = vec4((1.0 - x.x) * (1.0 - x.y), x.x * (1.0 - x.y), (1.0 - x.x) * x.y, x.x * x.y), heat = vec4(0.0), light = vec4(0.0);
    float whole = 0.0;
    for (int n = 0; n < 4; ++n) {
        NetKnot q = knot[at[n]];
        whole += q.at.w * share[n];
        heat += q.heat * share[n];
        light += q.light * share[n];
    }
    if (whole < 0.5) discard;
    gl_FragDepth = min(fr.range.x / max(dot(vWay.xyz, fr.camForward.xyz) * (s / far), fr.range.x), 1.0);

    float lod = log2(max(s * dot_ * texels(), 1.0)), fine = log2(max(s * dot_ * texels() * FINE, 1.0)), near = 1.0 - smoothstep(4.0, 6.0, fine);
    vec4 map = paintAt(r, lod), around = paintAt(r, lod + 3.0);
    float hue = slopesAt(r, lod).a;
    if (near > 0.0) {
        vec4 again = paintAt(copyAt(r, mix(RELIEF_LOW, RELIEF_HIGH, map.b), FINE), fine);
        map.r = clamp(map.r * mix(1.0, 0.35 + 1.3 * again.r, near), 0.0, 1.0);
        map.g = max(map.g, again.g * near * smoothstep(0.30, 0.60, map.g));
    }
    // Which way it leans, from four places around: all that the maps hold, small and large.
    const vec2 E = vec2(1.0, -1.0);
    float wide = max(1.2 * s * dot_, 1.5e-4);
    vec3 plain = normalize(r), lean = E.xyy * aboveLand(r + E.xyy * wide, s) + E.yyx * aboveLand(r + E.yyx * wide, s) +
                                      E.yxy * aboveLand(r + E.yxy * wide, s) + E.xxx * aboveLand(r + E.xxx * wide, s);
    vec3 n = normalize(vOut * normalize(lean)), flat_ = normalize(vOut * plain), ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);
    float open_ = dot(flat_, fr.sun.xyz) > -0.08 ? sunOn(normalize(fr.sun.xyz * vOut), r, s) : 0.0;
    vec3 shine = hot && light.a > 0.0 ? shockColor(heat.z, heat.w, 0.0) * (16.0 * light.a * frontLight(heat.z, heat.w, 0.0)) : vec3(0.0);
    vec4 own = hot ? vec4(heat.xy, 0.0, 0.0) : vec4(light.rgb, 0.0);
    if (painted()) dyed = crustPaint(0u, heat.x);
    outColor = vec4(groundLight(0u, here, ray, n, flat_, map, around, hue, open_, own, 0.0, shine, hot ? light.rgb : vec3(0.0), gl_FragDepth), 1.0);
    outGlow = vec4(0.0);
}

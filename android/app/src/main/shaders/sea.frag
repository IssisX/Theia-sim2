#version 460
// A sea of lava: molten rock that turns over in cells while it is hot, then rafts of crust that drift with the matter
// under them, with cracks between that glow as long as they are young. Needs what sea.vert hands over.
#include "particle.glsl"
#include "light.glsl"
#include "world.glsl"
#define AS_DEEP_AS_DRAWN  // so that nobody works out a sea that lies behind something
#include "crust.glsl"
#define SEA_SET 3
#define SEA_ACCESS readonly
#include "sea.glsl"

layout(location = 0) in vec4 vAt;
layout(location = 1) in vec4 vNormal;
layout(location = 2) in vec4 vLight;
layout(location = 3) flat in uint vBody;
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outGlow;

const float METERS = 6.371e6, MELTS = 2155.0;
const float SPEED = 7909.8;  // m/s for 1

// How hot the skin is that has grown on lava for `age` seconds: as much heat comes up through it as it radiates.
float skinHeat(float age) {
    float lets = 2.2 / (sqrt(2.5e-6 * max(age, 1.0)) * 5.67e-8), t = 1700.0;  // W/(m K) over how thick it is by then
    for (int k = 0; k < 4; ++k) t -= (t * t * t * t - lets * (MELTS - t)) / (4.0 * t * t * t + lets);
    return t;
}

struct Raft { uint who; vec2 at; float off; };  // where a point is on it, and how far from its middle by its own measure
Raft raftAt(uint who, vec3 p) {
    SeaRaft s = raft[who];
    vec3 a, b, d = p - s.at.xyz;
    alongGround(normalize(s.at.xyz - body[s.own.z].xyz), a, b);
    float turn = float(s.own.y & 1023u) * (6.2832 / 1024.0), c = cos(turn), e = sin(turn);
    vec2 q = vec2(dot(d, a * c + b * e), dot(d, b * c - a * e));
    float far = length(q);
    vec2 u = q / max(far, 1e-6);
    // Bays and capes: waves around its shore, of another size and turn on each.
    vec2 u2 = vec2(u.x * u.x - u.y * u.y, 2.0 * u.x * u.y), u3 = vec2(u2.x * u.x - u2.y * u.y, u2.x * u.y + u2.y * u.x),
         u5 = vec2(u3.x * u2.x - u3.y * u2.y, u3.x * u2.y + u3.y * u2.x), u8 = vec2(u5.x * u3.x - u5.y * u3.y, u5.x * u3.y + u5.y * u3.x);
    float shore = 1.0 + 0.10 * u2.x + 0.09 * u3.y + 0.06 * u5.x + 0.035 * u8.y;
    return Raft(who, q, sqrt(dot(d, d) * shore * shore + s.at.w));
}

void main() {
    if (vAt.w < 0.5) discard;
    if (cutOpen() && aboveCut(vAt.xyz) > 0.0) discard;
    vec3 out_;
    if (seaOf(vAt.xyz, out_) != vBody) discard;
    iron = false;
    standOn(vBody);
    edge = seaSize(vBody);
    vec3 n = normalize(vNormal.xyz), flat_ = n, ray = viewRay(gl_FragCoord.xy * fr.target.zw * 2.0 - 1.0);

    // The nearest raft, and the nearest shore of another one.
    uint o = seaRegion(vBody, out_) * SEA_NEAR, count = min(near_[o], SEA_NEAR - 1u);
    Raft mine = Raft(0u, vec2(0.0), 1e3);
    float next = 1e3;
    uint other = 0u;
    for (uint t = 1u; t <= count; ++t) {
        Raft r = raftAt(near_[o + t], vAt.xyz);
        if (r.off < mine.off) {
            next = mine.off;
            other = mine.who;
            mine = r;
        } else if (r.off < next) {
            next = r.off;
            other = r.who;
        }
    }
    float shore = 0.5 * fr.sea.z, opening = 0.0;
    if (count > 1u) {
        vec3 between = raft[other].at.xyz - raft[mine.who].at.xyz;
        float apart = max(length(between), 1e-4);
        shore = clamp((next * next - mine.off * mine.off) / (2.0 * apart), 0.0, 0.5 * (next + mine.off));
        opening = dot(unpackDrift(raft[other].own.x) - unpackDrift(raft[mine.who].own.x), between / apart) * SPEED;
    }

    // Rock and its bumps from a place of the baked maps that belongs to the raft. Where no raft is near, from right here.
    vec3 base = out_ / max(length(out_), 1e-6), own = base, ea, eb;
    if (count > 0u) {
        uint dice = raft[mine.who].own.y;
        base = normalize(vec3(ivec3(dice & 1023u, (dice >> 10) & 1023u, (dice >> 20) & 1023u)) - 511.3);
        own = normalize(raft[mine.who].at.xyz - body[vBody].xyz);
    }
    alongGround(base, ea, eb);
    vec3 q = base + (ea * mine.at.x + eb * mine.at.y) * (1.6 / edge);
    float dot_ = max(length(vec3(fwidth(vAt.x), fwidth(vAt.y), fwidth(vAt.z))), 1e-6);
    float lod = max(log2(dot_ * 1.6 * float(textureSize(earthPaint, 0).x) / (1.5708 * edge)), 0.0);
    vec4 map = textureLod(earthPaint, q, lod);
    vec3 lean = textureLod(earthSlopes, q, lod).xyz * 2.0 - 1.0;

    vec4 fine = textureLod(earthPaint, q.zxy * 1.0 + (ea * mine.at.y - eb * mine.at.x) * (5.0 / edge), lod + 0.8);
    float grain = 0.65 * map.r + 0.35 * fine.r;

    float kelvin = vNormal.w;
    // Above boiling rock hangs vapor that keeps the skin from cooling: no crust can last. It clears from the coldest places.
    float crusted = 1.0 - smoothstep(2900.0, 4600.0, kelvin + 1400.0 * (grain - 0.5) + 900.0 * vLight.w);
    float across = shore * METERS + 1200.0 * map.r;
    // The hotter it is below, the faster crust is torn apart, and the wider its cracks glow.
    float tears = mix(5.0, 80.0, smoothstep(2200.0, 4400.0, kelvin)) + 0.5 * max(opening, 0.0);
    float cold = skinHeat(across / tears);
    // Lava comes up in the middle of a cell and has cooled by the time it goes down at its rim. Boiling, it loses heat too
    // fast to be seen much hotter than 3500 K.
    float mid = smoothstep(0.0, 0.5 * fr.sea.z, shore);
    float top = kelvin / sqrt(1.0 + (kelvin * kelvin) / (3700.0 * 3700.0));
    // Between its bright threads a dull skin forms and is torn again, or it would look like fog.
    float thread = 1.0 - abs(2.0 * smoothstep(0.2, 0.8, grain) - 1.0);
    float turned = top * (mix(0.62, 1.0, mid) * mix(0.50, 0.92, smoothstep(0.3, 0.7, map.r)) + 0.34 * pow(thread, 6.0));
    // Crust spreads over a cell from its middle, where it is left in peace the longest.
    float skin = smoothstep(0.0, 0.35, crusted - 0.65 * (1.0 - mid) * (1.0 - crusted));
    float surface = mix(turned, max(cold, 700.0 * (1.0 - smoothstep(0.0, 0.02, shore))), skin);

    bool hot = filmed();
    vec3 a, b;
    alongGround(own, a, b);
    float rough = mix(0.25, 1.0, skin);
    n = normalize(n + (a * dot(lean, ea) + b * dot(lean, eb)) * rough);
    float up = dot(flat_, fr.sun.xyz), day = max(dot(n, fr.sun.xyz), 0.0) * smoothstep(-0.08, 0.10, up);
    if (!hot) {
        outColor = vec4(overCore(vLight.rgb * (0.34 + 0.72 * day) * (0.75 + 0.5 * map.r), map, 1.0, gl_FragCoord.z), 1.0);
        outGlow = vec4(0.0);
        return;
    }
    vec4 g = sampleRamp(RAMP_BLACKBODY, surface / RAMP_MAX_KELVIN);
    vec3 glow = g.rgb * g.w;
    glow /= 1.0 + 0.25 * max(glow.r, max(glow.g, glow.b));
    vec3 sun = vec3(fr.light.x * day);
    if ((fr.mode.y & LOOK_SUN) != 0u && day > 0.0) sun *= otherShade(vBody, vAt.xyz) * sunThrough(vBody, up);
    vec3 rock = mix(vec3(0.030, 0.026, 0.025), vec3(0.150, 0.125, 0.108), map.r);
    if (painted()) dye(vLight.rgb, rock, glow);
    vec3 c = glow + rock * (fr.light.y + sun + (painted() ? vec3(0.0) : vLight.rgb));
    // Next to nothing of the core gets through molten rock.
    float core = fr.quality.w > 0.0 ? texelFetch(coreDepthTex, ivec2(gl_FragCoord.xy), 0).r : 0.0;
    if (core > 0.0 && core < gl_FragCoord.z) {
        float cover = (fr.range.x / core - fr.range.x / gl_FragCoord.z) / max(edge - fr.world[vBody].y, 0.05);
        c = mix(c, texelFetch(coreTex, ivec2(gl_FragCoord.xy), 0).rgb, fr.quality.w * min(exp(-2.6 * cover), 1.0) * 0.8);
    }
    outColor = vec4(c, 1.0);
    outGlow = vec4(0.0);
}

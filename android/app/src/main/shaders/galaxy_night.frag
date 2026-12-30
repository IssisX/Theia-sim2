#version 460
// The last step of a scene of galaxies when the eye stands on Earth: their light over mountains and a lake. Land, trees and water are
// painted, nothing of them is calculated. The sky is, and the lake shows what is over it, still as in a picture that took all night.
//
// All of it is so far away that only the way counts in which one looks: how far around from what is ahead, in turns, and how high,
// as the tangent of the angle above the horizon.
#include "render_common.glsl"
#include "tone.glsl"
layout(set = 1, binding = 2) uniform sampler2D lightTex;
layout(set = 1, binding = 3) uniform sampler2D glowTex;
layout(location = 0) out vec4 outColor;

const float SHORE = -0.014;  // where the lake ends
const float ROUND = 6.2831853;

float lit;  // how brightly the sky shines on the land

uint mixed(uint x) {
    x = (x ^ (x >> 16)) * 0x45D9F3Bu;
    x = (x ^ (x >> 16)) * 0x45D9F3Bu;
    return x ^ (x >> 16);
}
float dice(uint k, uint salt) { return float(mixed(k * 2654435u + salt * 40503u + 77u) & 0xFFFFu) / 65535.0; }

// Random values around the horizon, `n` of them, with straight ways between them, or with round ones.
float around(float turn, uint n, uint salt) {
    float x = fract(turn) * float(n);
    uint k = min(uint(x), n - 1u);
    return mix(dice(k, salt), dice((k + 1u) % n, salt), x - float(k));
}
float smoothly(float turn, uint n, uint salt) {
    float x = fract(turn) * float(n), f = fract(x);
    uint k = min(uint(x), n - 1u);
    return mix(dice(k, salt), dice((k + 1u) % n, salt), f * f * (3.0 - 2.0 * f));
}
float noise2(vec2 p, uint salt) {
    vec2 i = floor(p), f = p - i;
    f = f * f * (3.0 - 2.0 * f);
    uvec2 a = uvec2(ivec2(i) + 40000);
    uint row = a.x + a.y * 7919u, above = row + 7919u;
    return mix(mix(dice(row, salt), dice(row + 1u, salt), f.x), mix(dice(above, salt), dice(above + 1u, salt), f.x), f.y);
}

// The outline of mountains: peaks with smaller and smaller ones on them, down to what one dot can show. 0 to 1.
float peaks(float turn, uint n, uint salt, float rough, float dot_) {
    float sum = 0.0, much = 1.0 - rough;
    for (int k = 0; k < 8 && ROUND > 2.0 * dot_ * float(n); ++k) {
        sum += much * around(turn, n, salt + uint(k));
        much *= rough;
        n = 2u * n + 1u;
    }
    return sum;
}
// Their faces: ribs with smaller and smaller ones on them, that come down from the outline. x: how far it stands out there, 0 to 1,
// y: the same a little to the right.
vec2 ribs(vec2 p, float dots) {
    vec2 sum = vec2(0.0), before = vec2(1.0);
    float much = 0.5;
    for (uint k = 0u; k < 6u && dots > 2.5; ++k) {
        vec2 v = 1.0 - abs(2.0 * vec2(noise2(p, 131u + k), noise2(p + vec2(0.22, 0.0), 131u + k)) - 1.0);
        v *= v;
        sum += much * v * before;
        before = clamp(1.6 * v, 0.0, 1.0);
        much *= 0.62;
        dots *= 0.47;
        p = mat2(1.94, 0.80, -0.80, 1.94) * p + 7.3;
    }
    return sum;
}

// Conifers side by side: how much of the dot they cover. `n` around the horizon, `tall` ones, as many as `thick` says.
float trees(float turn, float high, float dot_, uint n, uint salt, float tall, float thick) {
    float x = fract(turn) * float(n), covers = 0.0, wide = dot_ * float(n) / ROUND, slim = tall * float(n) / ROUND;
    int k = int(x);
    for (int j = -1; j <= 1; ++j) {
        uint one = uint((k + j + int(n)) % int(n));
        float a = dice(one, salt), b = dice(one, salt + 1u), top = tall * (0.40 + 0.60 * a * a), down = (top - high) / top;
        if (down < 0.0 || dice(one, salt + 2u) > thick) continue;
        float at = x - (float(k + j) + 0.15 + 0.70 * b), row = down * (15.0 + 9.0 * b) + (at > 0.0 ? 0.35 : 0.0);
        float branch = 0.38 + 0.62 * fract(row) * (0.35 + 0.95 * dice(one * 31u + uint(row) + (at > 0.0 ? 13u : 0u), salt + 3u));
        float reach = slim * (0.010 + (0.17 + 0.07 * b) * pow(down, 0.85) * branch) * (0.45 + 0.55 * a);
        covers = max(covers, 1.0 - smoothstep(reach - 0.7 * wide, reach + 0.7 * wide, abs(at)));
    }
    return covers;
}

vec3 starsAt(ivec2 dot_, vec2 uv) {
    vec3 color = texelFetch(lightTex, dot_, 0).rgb;
    float fuzzy = fr.quality.z;
    if (fuzzy > 0.0) color = color * (1.0 - 0.85 * fuzzy) + textureLod(glowTex, uv, 0.0).rgb * (0.30 * fuzzy);
    return color;
}
// What the air does to the light of the sky: the lower, the dimmer and redder, and it glows a little by itself.
vec3 throughAir(vec3 light, float high, float much) {
    float rises = max(high, 0.0) / sqrt(1.0 + high * high);
    return light * mix(vec3(1.0), exp(-vec3(0.030, 0.045, 0.070) / (rises + 0.05)), much) + vec3(0.010, 0.022, 0.034) * (much * exp(-9.0 * rises));
}

const vec3 COOL = vec3(0.42, 0.62, 1.0), WARM = vec3(1.0, 0.80, 0.58);
vec3 haze() { return vec3(0.050, 0.072, 0.105) * lit; }

// All that rises over the far shore. a: how much of what is behind it that hides.
vec4 landAt(float turn, float high, float dot_) {
    vec4 land = vec4(0.0);
    if (high < 0.26) {
        // High mountains, lower where one looks at first.
        float massif = smoothly(turn + 0.53, 9u, 20u), aside = 26.0 * (fract(turn + 0.5) - 0.5), size = (0.10 + 0.20 * massif * massif) * (1.0 - 0.45 * exp(-aside * aside));
        float ridge = 0.015 + size * peaks(turn, 23u, 31u, 0.50, dot_), below = ridge - high;
        if (below > -dot_) {
            float wide = 0.075;  // of the largest ribs
            vec2 rib = ribs(vec2(turn * ROUND / wide + 0.8 * noise2(vec2(turn * 90.0, below * 22.0), 130u), max(below, 0.0) / (1.7 * wide)), wide / dot_);
            float leans = clamp(2.4 * (rib.x - rib.y), -1.0, 1.0), light_ = 0.5 + 0.5 * leans, rock = smoothstep(0.10, 0.42, abs(leans) * 0.55 + rib.x * 0.55 - 1.3 * (high - 0.03));
            vec3 snow = COOL * 0.11 + WARM * (0.30 * light_ * light_), bare = COOL * 0.030 + WARM * (0.050 * light_);
            vec3 color = mix(mix(snow, bare, rock) * lit, haze(), 0.85 * exp(-max(high, 0.0) / 0.035));
            land = vec4(color, smoothstep(-dot_, dot_, below));
        }
        // Hills with woods, one behind the other, each nearer one darker.
        for (uint k = 0u; k < 3u; ++k) {
            float near = float(k), tall = 0.052 - 0.016 * near;
            ridge = tall * (0.25 + 1.0 * peaks(turn + 0.31 * near, 17u + 6u * k, 57u + 20u * k, 0.45, dot_) * smoothly(turn, 13u, 90u + k)) + 0.004 * dice(uint(fract(turn) * 4200.0), 95u + k) - 0.012;
            vec3 color = mix(COOL * (0.050 - 0.013 * near) * lit, haze(), 0.45 * exp(-max(high - SHORE, 0.0) / (0.010 - 0.002 * near)));
            land = mix(land, vec4(color, 1.0), smoothstep(-dot_, dot_, ridge - high));
        }
        if (high < SHORE + 0.040) {
            float on = high - SHORE, grove = smoothly(turn, 70u, 99u);
            land = mix(land, vec4(COOL * 0.016 * lit, 1.0), trees(turn, on, dot_, 1500u, 91u, 0.036 * (0.35 + 0.65 * grove), 0.95));
            land = mix(land, vec4(COOL * 0.009 * lit, 1.0), max(trees(turn + 0.0071, on, dot_, 1100u, 17u, 0.030 * (0.25 + 0.75 * grove), 0.85), 1.0 - smoothstep(0.0030 - dot_, 0.0030 + dot_, on)));
        }
    }
    return land;
}

void main() {
    vec2 uv = gl_FragCoord.xy * fr.target.zw;
    vec3 way = viewRay(uv * 2.0 - 1.0), up = fr.ground.xyz, ahead = fr.groundLook.xyz, right = cross(ahead, up);
    lit = fr.groundLook.w;
    float east = dot(way, right), north = dot(way, ahead), flat_ = max(length(vec2(east, north)), 1e-4), turn = atan(east, north) / ROUND;
    // On the flight there is no land before its end. Then it comes up.
    float there = smoothstep(0.72, 1.0, fr.ground.w), sinks = 1.2 * (1.0 - there) * (1.0 - there);
    float high = dot(way, up) / flat_ + sinks, dot_ = 2.0 / (fr.camPos.w * fr.target.y) / (flat_ * flat_);
    bool data = fr.mode.x != VIEW_THERMAL;

    // What there is to see lies that way: straight ahead, or up from the lake.
    float turned = turn, seenAt = high, fine = dot_, gone = there, mirrors = 1.0;
    vec3 sky = starsAt(ivec2(gl_FragCoord.xy), uv), color = sky;
    if (high < SHORE) {
        float down = -high / sqrt(1.0 + high * high);
        vec2 place = vec2(east, north) / flat_ / -high;
        float sway = (noise2(place * vec2(2.3, 5.1), 42u) - 0.5) * 0.010 + (noise2(place * vec2(9.0, 17.0), 43u) - 0.5) * 0.004;
        turned += sway * 0.05;
        seenAt = 2.0 * SHORE - high + sway * smoothstep(0.0, 0.12, SHORE - high);
        fine = 2.0 * dot_;
        gone = 1.0;
        mirrors = 0.05 + 0.95 * pow(1.0 - down, 4.0);
        vec3 from = sin(turned * ROUND) * right + cos(turned * ROUND) * ahead + up * (seenAt - sinks);
        vec4 q = fr.viewProj * vec4(fr.camPos.xyz + from, 1.0);
        vec2 at = q.xy / max(q.w, 1e-4) * 0.5 + 0.5, rim = smoothstep(vec2(0.0), vec2(0.03), min(at, 1.0 - at));
        float seen = q.w > 0.05 ? rim.x * rim.y : 0.0;
        color = COOL * 0.010 * lit;  // where the picture does not show what is up there
        if (seen > 0.0) color = mix(color, 0.55 * textureLod(lightTex, at, 0.0).rgb + 0.34 * textureLod(glowTex, at, 0.0).rgb, seen);
    }
    vec4 land = landAt(turned, seenAt, fine);
    color = mix(throughAir(color, seenAt, gone), land.rgb, land.a);
    if (high < SHORE) color = color * mirrors * vec3(0.86, 0.93, 1.0) + haze() * (0.55 * exp(-(SHORE - high) / 0.012));  // with mist over the far end
    // The bank on this side, with its trees. It comes closer to the left and to the right.
    float side = abs(fract(turn + 0.5) - 0.5) * ROUND, sides = smoothstep(0.34, 0.80, side);
    float bank = -0.125 - 0.60 * exp(-pow(side / 0.46, 4.0)) + 0.030 * (smoothly(turn, 60u, 71u) - 0.5) + 0.008 * (smoothly(turn, 700u, 72u) - 0.5);
    if (high < bank + 0.46) {
        float wood = max(trees(turn + 0.013, high - bank, dot_, 46u, 73u, 0.44 * sides + 0.02, 0.60), trees(turn, high - bank, dot_, 120u, 83u, 0.21 * sides + 0.02, 0.75));
        color = mix(color, COOL * 0.006 * lit, max(wood, 1.0 - smoothstep(bank - dot_, bank + dot_, high)));
    }
    color = mix(sky, color, smoothstep(0.0, 0.3, there));

    if (data) {  // where many stars are in one dot their color stays what the legend says
        float most = max(color.r, max(color.g, color.b));
        color *= (1.0 - exp(-most)) / max(most, 1e-6);
    }
    outColor = vec4(color == vec3(0.0) ? color : shownAs(color, data, gl_FragCoord.xy), 1.0);
}

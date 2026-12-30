#version 460
// The air of a star that is whole: a red seam at its rim, a glow and pale rays that go far out. From afar the star is a bright
// point, and an eye sees that wider than it is.
#include "space.glsl"
#include "fit.glsl"
#include "cover.glsl"
#include "air_of_star.glsl"
#include "flames.glsl"
layout(location = 0) flat in vec4 vEye;
layout(location = 1) flat in vec4 vAhead;
layout(location = 2) flat in vec4 vAside;
layout(location = 3) flat in vec4 vAbove;
layout(location = 4) flat in vec4 vPoint;
layout(location = 5) flat in vec4 vColor;
layout(location = 6) flat in vec4 vLook;
layout(location = 7) flat in vec4 vSway;
layout(location = 8) flat in vec4 vSide;
layout(location = 9) flat in uint vStar;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 uv = placeOf(gl_FragCoord.xy), at = fromMiddle(uv), gas = gasAt(uv);
    // Gas in front of it. How far away gas is is known to a few in a thousand. And where a black hole is about as far away as the
    // star, some of the star's own gas is in the next layer: that is drawn after its air, but hides it all the same.
    bool here = gas.x >= 0.002 && gas.y > pc.from && gas.y <= pc.to, before = here && gas.y < 0.995 * vLook.z - 1.3 * vColor.w, first = here && !before;
    bool next = gas.y > pc.to && gas.y < vLook.z + STAR_REACH * vColor.w;
    float dim = before || next ? 1.0 - gas.x : 1.0;
    if (pc.which == FIRST && !first) discard;
    // That of a point lies over a small disc as well, or that would be a dark spot in its own glow. In dp.
    vec3 look = fr.camForward.xyz + fr.camRight.xyz * (at.x * fr.camRight.w / fr.camPos.w) - fr.camUp.xyz * (at.y / fr.camPos.w);
    float size2 = dot(look, look), along = dot(vPoint.xyz, look);
    vec3 light = vec3(0.0);
    if (along > 0.0 && vPoint.w > 0.0) {
        vec3 aside = look * along - vPoint.xyz * size2;
        float dp = vSway.z * sqrt(size2) / along, disc = dp * vColor.w, out_ = max(dp * length(aside) / size2, disc);
        if (out_ < POINT_REACH) {
            float over = 1.0 - smoothstep(3.0, SMALL_DISC, disc), share = pc.which == FIRST ? over : (first ? 0.0 : over) + (1.0 - over) * dim;
            light = (vPoint.w * share * (1.0 - smoothstep(6.0, POINT_DISC, disc)) * 2.4 / (1.0 + 0.10 * out_ * out_) * exp(-0.03 * out_)) * mix(vColor.rgb, vec3(1.0), 0.25);
        }
    }
    outColor = vec4(light, 0.0);
    if (pc.which == FIRST || vLook.x <= 0.0) return;
    vec4 ahead = vAhead + vAside * at.x + vAbove * at.y;
    Past p = pastStar(vEye.xyz, ahead.xyz, outlineAt(vStar, at));
    if (p.b > AIR_REACH) return;
    // An eye right beside a star that looks past it has only some of its air before it, and none with the star behind it.
    float there = vLook.x * dim * smoothstep(-0.6, 0.6, p.along / length(vEye.xyz)), rim = vLook.y, high = max(p.b - rim, 0.0) * p.wide;
    if (next) {  // up to its rim that gas will look solid, see space_gas.frag
        float half_ = 0.8 * vEye.w * dotAngle();
        there = vLook.x * (1.0 - smoothstep(0.02, 0.15, gas.x) * (1.0 - smoothstep(-half_, half_, p.b - rim)));
    }
    // Where gas goes on beyond the rim there is none to lie on, but higher up it is there all the same.
    there *= airLeft(vSide, p.off / max(p.b * p.wide, 1.0)) * mix(p.firm, 1.0, smoothstep(0.05, 0.50, high));
    if (cutOpen()) {  // the air of that half is gone as well
        float top = aboveCut(fr.camPos.xyz), fall = -ahead.w / p.far;
        there *= smoothstep(-0.04, 0.04, (p.along * fall - top) * vLook.w);
    }
    // Rays: what is along one way from the star has the same pattern.
    vec3 way = p.off / max(p.b * p.wide, 1e-4), sway = vec3(vSway.xy, 0.0);
    float lod = log2(max(vEye.w * dotAngle() / max(p.b, 0.5), 1e-6));
    float rays = smoothstep(0.30, 0.78, 0.65 * grain(way + sway, lod, 0.55).b + 0.35 * grain(way.zxy, lod, 1.7).b);
    float hot = hotness(vColor.rgb), inner = exp(-high / 0.06) * 0.22 + exp(-high / 0.38) * (0.04 + 0.26 * rays);
    float outer = (0.01 + 0.07 * rays * rays) / (1.0 + 7.0 * high * high) * (1.0 - smoothstep(3.0, AIR_REACH, p.b));
    light += there * (mix(vColor.rgb, mix(vec3(1.0, 0.55, 0.28), vec3(0.42, 0.58, 1.10), hot), 0.45) * inner + vec3(0.80, 0.86, 1.0) * outer);
    if (high < FLAMES_REACH) light += there * flamesAt(p.off / (p.wide * rim), p.ray, vEye.w * dotAngle() / (p.wide * rim), hot);
    outColor.rgb = light;
}

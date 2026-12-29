#version 460
// A planet beside stars: as much of the picture as it may cover, also where a black hole shows it once more.
#include "space.glsl"
#include "lens.glsl"
#include "cover.glsl"
#include "globe.glsl"
layout(location = 0) flat out uint vPlanet;

// All within the angle `wide` around `way`.
vec4 coneOf(vec3 way, float wide) { return wide > 1.3 ? EVERYWHERE : boxOf(way, sin(wide)); }

void main() {
    uint k = uint(gl_InstanceIndex);
    vPlanet = k;
    vec3 to = fr.globe[k].xyz - fr.camPos.xyz;
    float far = max(length(to), 1e-6), depth = globeDepth(k), size = fr.globe[k].w * max(fr.globeLong[k].w, 1.0) * (GLOBE_REACH + globeCloud(k));
    vec4 box = NOWHERE;
    if (depth > 0.0) {
        to /= far;
        // A hole moves what is behind it away from itself, by `pull` / that angle, and shows it once more on its other side. Holes that
        // are near it in the picture may show it anywhere around themselves, up to where it is farthest out. The rest only moves it.
        float wide = asin(min(size / far, 1.0)), moved = 0.0;
        vec3 hole[MAX_HOLES];
        vec2 lens[MAX_HOLES];  // pull, how far apart the two are
        for (uint i = 0u; i < MAX_HOLES; ++i) {
            lens[i] = vec2(0.0, 10.0);
            float horizon = fr.hole[i].w;
            if (horizon <= 0.0) continue;
            hole[i] = fr.hole[i].xyz - fr.camPos.xyz;
            float dist = max(length(hole[i]), 1e-3 * horizon);
            hole[i] /= dist;
            lens[i] = vec2(3.0 * horizon * max(far - dist, 0.0) / (dist * far), 2.0 * asin(min(0.5 * length(to - hole[i]), 1.0)));
            moved += 3.0 * horizon / min(dist, far);
            if (lens[i].y * lens[i].y > 9.0 * lens[i].x) moved += 1.2 * lens[i].x / lens[i].y;
        }
        bool alone = true;
        for (uint i = 0u; i < MAX_HOLES && fr.hole[i].w > 0.0; ++i) {
            float pull = lens[i].x, apart = lens[i].y, half_ = 0.5 * (apart + wide);
            if (pull <= 0.0) continue;
            if (apart * apart <= 9.0 * pull) {
                box = bothOf(box, coneOf(hole[i], 1.1 * (half_ + sqrt(half_ * half_ + pull)) + moved));
                alone = false;
            } else {
                float other = pull / max(apart - wide, 0.1 * apart);
                if (other + moved > 2.0 * fr.hole[i].w / length(fr.hole[i].xyz - fr.camPos.xyz)) box = bothOf(box, coneOf(hole[i], 1.2 * other + moved));
            }
        }
        if (alone) box = bothOf(box, coneOf(to, wide * 1.3 + moved));
    }
    gl_Position = cornerOf(box, gl_VertexIndex, pc.texel);
}

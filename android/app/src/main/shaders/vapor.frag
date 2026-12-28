#version 460
// Looks through the cloud: light that reaches the eye, and in alpha how much of what is behind it can still be seen.
#include "particle.glsl"
#include "balls.glsl"
#include "vapor.glsl"
layout(set = 2, binding = 0) uniform sampler3D cloudTex;  // the boxes on top of each other
layout(std430, set = 2, binding = 1) readonly buffer SumBlock { int reach[VAPOR_HEAD]; };
layout(set = 2, binding = 2) uniform sampler3D swirlTex;  // see vapor_noise.comp
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

const int STEPS = 64;
const float SWIRL_LASTS = 3.0;  // code time

// How fast the cloud turns at this distance from Earth's axis.
float turning(float away) {
    float ring = clamp(away / VAPOR_RING - 0.5, 0.0, float(VAPOR_RINGS) - 1.001);
    int i = 6 + 2 * int(ring);
    vec2 sum = mix(vec2(reach[i], reach[i + 1]), vec2(reach[i + 2], reach[i + 3]), fract(ring));
    return sum.x > 0.0 ? sum.y / (16.0 * sum.x) : 0.0;
}

vec4 swirlAt(vec3 p, float turn, float round_) {
    float s = sin(turn), c = cos(turn);
    p.xy = mat2(c, s, -s, c) * p.xy;
    return textureLod(swirlTex, p * 0.45 + fract(round_ * vec3(0.37, 0.61, 0.83)), 0.0);
}

// Swirls go with the cloud and are drawn out where it turns faster inside than outside. Before that goes too far, others
// take over. 0 to 1, a half on average.
float swirl(vec3 p) {
    float spin = turning(length(p.xy)), a = fr.vapor.w / SWIRL_LASTS, b = a + 0.5;
    float much = 1.0 - abs(2.0 * fract(a) - 1.0);
    vec4 n = swirlAt(p, -spin * (fract(a) - 0.5) * SWIRL_LASTS, floor(a)) * much +
             swirlAt(p, -spin * (fract(b) - 0.5) * SWIRL_LASTS, floor(b) + 0.5) * (1.0 - much);
    float lumps = dot(n, vec4(0.55, 0.25, 0.13, 0.07));
    return 0.5 + (lumps - 0.48) * 1.6 / sqrt(much * much + (1.0 - much) * (1.0 - much));
}

void main() {
    vec3 ray = viewRay(vUv * 2.0 - 1.0), o = fr.camPos.xyz - fr.planet.xyz;
    outColor = vec4(0.0, 0.0, 0.0, 1.0);
    vec3 to = 1.0 / mix(ray, vec3(1e-6), lessThan(abs(ray), vec3(1e-6)));
    vec3 a = (vec3(reach[0], reach[1], reach[2]) / 1024.0 - o) * to, b = (vec3(reach[3], reach[4], reach[5]) / 1024.0 - o) * to;
    float from = max(max(min(a.x, b.x), max(min(a.y, b.y), min(a.z, b.z))), 0.0);
    float until = min(max(a.x, b.x), min(max(a.y, b.y), max(a.z, b.z)));
    float d = ballDepth(vUv);
    if (d > 0.0) until = min(until, fr.range.x / (d * dot(ray, fr.camForward.xyz)));
    if (cutOpen()) {  // only below the cut
        float cut = -o.z * to.z;
        if (o.z > 0.0) from = ray.z < 0.0 ? max(from, cut) : 1e6;
        else if (ray.z > 0.0) until = min(until, cut);
    }
    if (from >= until) return;
    // As many steps as cells on the way, or longer ones where that is too much.
    float cells = 0.0, inner = 0.0;
    for (int k = 0; k < VAPOR_BOXES; ++k) {
        vec3 half_ = (0.5 * vec3(VAPOR_BOX) - 1.0) * vaporCell(k), u = (-half_ - o) * to, w = (half_ - o) * to;
        float in_ = max(max(min(u.x, w.x), max(min(u.y, w.y), min(u.z, w.z))), from);
        float out_ = min(min(max(u.x, w.x), min(max(u.y, w.y), max(u.z, w.z))), until), long_ = max(out_ - in_, 0.0);
        cells += (long_ - inner) / vaporCell(k);
        inner = long_;
    }
    float stride = max(0.8, cells / float(STEPS - 2));
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float t = from + jitter * 0.04 * stride, open_ = 1.0;
    vec3 light = vec3(0.0);
    for (int i = 0; i < STEPS && t < until && open_ > 0.01; ++i) {
        vec3 p = o + ray * t;
        int k = min(vaporBox(p, 1.0), VAPOR_BOXES - 1);
        float side = vaporCell(k), way = min(stride * side, until - t);
        vec3 at = clamp((p + ray * (0.5 * way)) / side + 0.5 * vec3(VAPOR_BOX), vec3(0.5), vec3(VAPOR_BOX) - 0.5);
        vec4 c = textureLod(cloudTex, vec3(at.xy, at.z + float(VAPOR_HIGH * k)) / vec3(VAPOR_BOX.xy, VAPOR_HIGH * VAPOR_BOXES), 0.0);
        if (c.a > 1e-4) {
            float s = clamp(swirl(p), 0.0, 1.0);
            // Thin places tear into wisps. Where the cloud is dense it is also cooler, and in the gaps it shines from below.
            float left = max(c.a * (0.35 + 1.3 * s) - 0.9 * (1.0 - s), 0.0) / c.a;
            c *= left;
            c.rgb *= exp((0.5 - s) * vec3(1.6, 2.4, 3.2));
        }
        float stopped = 1.0 - exp(-c.a * way);
        light += c.rgb * (open_ * stopped / max(c.a, 1e-5));
        open_ *= 1.0 - stopped;
        t += way;
    }
    outColor = vec4(light, open_);
}

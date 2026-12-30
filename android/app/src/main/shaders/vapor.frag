#version 460
// Looks through the cloud: light that reaches the eye, and in alpha how much of what is behind it can still be seen.
#include "particle.glsl"
#include "balls.glsl"
#include "vapor.glsl"
layout(set = 2, binding = 0) uniform sampler3D cloudTex;  // the boxes on top of each other, see vapor_light.comp
layout(std430, set = 2, binding = 1) readonly buffer SumBlock { int reach[6]; };
layout(set = 2, binding = 2) uniform sampler3D swirlTex;  // see vapor_noise.comp
layout(set = 2, binding = 3) uniform sampler3D flowTex;   // see vapor_flow.comp: how it moves, and above that its paint
layout(std430, set = 2, binding = 4) readonly buffer RampBlock { vec4 ramp[]; };
#include "look.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

const int STEPS = 64;
const float SUNLIT = 0.10;  // of the light that falls on it, the cloud gives back
// How torn the cloud is, from smooth fog to threads with an edge.
float crisp() { return 1.0 - 0.5 * fr.quality.z; }

// Swirls go with the gas: around Earth's axis, and away from Earth or toward it. Where it turns faster inside than outside
// they are drawn out into streaks. Before that goes too far others take over. x: 0 to 1, a half on average, y: how much of
// them is left, because they are as coarse as the steps are long or a dot of the picture is wide. `before`: where the last
// step looked.
vec2 swirl(vec3 p, vec3 v, float way, float dot_, inout vec3 before[2]) {
    float turn = (p.x * v.y - p.y * v.x) / (dot(p.xy, p.xy) + 0.02);
    float grow = dot(v, p) / (dot(p, p) + 0.02);
    vec2 sum = vec2(0.0);
    for (int j = 0; j < 2; ++j) {
        float a = -turn * fr.swirl[j].x, s = sin(a), c = cos(a);
        vec3 q = vec3(c * p.x - s * p.y, s * p.x + c * p.y, p.z) * (exp(-grow * fr.swirl[j].x) * fr.swirl[j].z);
        float far = max(before[j].x > 1e5 ? way * fr.swirl[j].z : length(q - before[j]), dot_ * fr.swirl[j].z);
        before[j] = q;
        float level = log2(max(far * 0.5 * float(VAPOR_NOISE), 1.0));
        vec4 n = textureLod(swirlTex, q + fr.swirl[j].w * vec3(1.0, 3.7, 7.3), level);
        sum += vec2(dot(n, vec4(0.55, 0.25, 0.13, 0.07)), 1.0 / (1.0 + 0.7 * level)) * fr.swirl[j].y;
    }
    return vec2(clamp(0.5 + (sum.x - 0.48) * mix(1.3, 3.6, crisp()) / length(vec2(fr.swirl[0].y, fr.swirl[1].y)), 0.0, 1.0), sum.y);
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
    vec3 light = vec3(0.0), before[2] = vec3[2](vec3(1e6), vec3(1e6));
    for (int i = 0; i < STEPS && t < until && open_ > 0.01; ++i) {
        vec3 p = o + ray * t;
        int k = min(vaporBox(p, 1.0), VAPOR_BOXES - 1);
        float side = vaporCell(k), way = min(stride * side, until - t);
        p += ray * (0.5 * way);
        vec3 at = p / side + 0.5 * vec3(VAPOR_BOX);
        vec3 in_ = clamp(at, vec3(0.5), vec3(VAPOR_BOX) - 0.5);
        vec4 c = textureLod(cloudTex, vec3(in_.xy, in_.z + float(VAPOR_HIGH * k)) / vec3(VAPOR_BOX.xy, VAPOR_HIGH * VAPOR_BOXES), 0.0);
        t += way;
        if (c.a < 1e-4) {
            before[0].x = before[1].x = 1e6;
            continue;
        }
        in_ = clamp(at / float(VAPOR_FLOW), vec3(0.5), vec3(FLOW_BOX) - 0.5);
        vec3 cell_ = vec3(in_.xy, in_.z + float(FLOW_BOX.z * k)) / vec3(FLOW_BOX.xy, 2 * FLOW_BOX.z * VAPOR_BOXES);
        vec4 v = textureLod(flowTex, cell_, 0.0);
        vec2 s = swirl(p, v.xyz / max(v.w, 1e-6), way, 4.0 * t / (fr.camPos.w * fr.target.y), before);
        float heat = c.r / c.a, sun = c.g / c.a;
        // Thin places tear into wisps. Where the cloud is dense it is also cooler, and in the gaps it shines from below.
        float dense = max(c.a * (0.35 + 1.3 * s.x) - mix(0.2, 2.0, crisp()) * s.y * (1.0 - s.x), 0.0);
        heat *= 1.0 + mix(0.5, 1.3, crisp()) * (0.5 - s.x);
        vec4 glow = sampleRamp(RAMP_BLACKBODY, heat * 1000.0 / RAMP_MAX_KELVIN);
        vec3 shine = glow.rgb * (glow.w / (1.0 + 0.25 * glow.w));
        vec3 lit = vec3(sun * SUNLIT / (1.0 + 6.0 * glow.w)) * vec3(1.0, 0.93, 0.86);  // next to a glow of its own the sun does not count
        if (fr.mode.x != VIEW_THERMAL) {
            vec4 q = textureLod(flowTex, cell_ + vec3(0.0, 0.0, 0.5), 0.0);
            vec3 paint = fr.mode.x == VIEW_VELOCITY ? sampleRamp(RAMP_VELOCITY, length(v.xyz + fr.planetVel.xyz * v.w) / max(v.w, 1e-6) / (fr.gas.z > 0.0 ? fr.gas.z : RAMP_MAX_SPEED)).rgb : q.rgb / max(q.w, 1e-6);
            if (painted()) {
                dye(paint, lit, shine);
            } else {  // as the balls: light shades a data color, and never tints it
                shine = paint * (0.45 + 0.9 * s.x);
                lit = vec3(0.0);
            }
        }
        shine += lit;
        float left = exp(-dense * way);
        light += shine * (open_ * (1.0 - left));
        open_ *= left;
    }
    outColor = vec4(light, open_);
}

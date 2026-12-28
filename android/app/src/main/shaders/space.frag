#version 460
// The picture of a scene with stars: glowing gas, black holes with what is on its last rounds around them, and the sky, whose
// light they bend.
#include "particle.glsl"
#include "lens.glsl"
#include "noise.glsl"
#include "sky.glsl"
#include "tone.glsl"
layout(std430, set = 0, binding = 3) readonly buffer RampBlock { vec4 ramp[]; };
#include "look.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(set = 1, binding = 2) uniform sampler2D bloomTex;
layout(set = 1, binding = 12) uniform sampler2D frontTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

// In horizons. Nearer than the first of them nothing goes around a hole any more, it falls in.
const float DISC_IN = 3.0, DISC_OUT = 14.0, PI = 3.14159265;

// Light of the disc where the path of a ray crosses it, at `r` times the place `at`, going `way`, and how opaque it is there.
vec4 discLight(vec3 axis, vec3 at, float r, vec3 way, float glow) {
    float fade = smoothstep(DISC_IN, DISC_IN + 0.5, r) * (1.0 - smoothstep(0.45 * DISC_OUT, DISC_OUT, r));
    if (fade <= 0.0) return vec4(0.0);
    vec3 round_ = cross(axis, at);
    // What comes toward the eye is brighter and bluer, and climbing out costs all of its light some.
    float fast = sqrt(0.5 / (r - 1.0)), toward = dot(round_, -way);
    float shift = sqrt((1.0 - fast * fast) * (1.0 - 1.0 / r)) / (1.0 - fast * toward);
    vec3 x = normalize(cross(axis, vec3(0.137, 0.942, 0.305))), y = cross(axis, x);
    float turn = atan(dot(at, y), dot(at, x));
    // Swirls that the inside, being faster, draws out. Before they are too long, others have taken over.
    float speed = 1.7 * pow(DISC_IN / r, 1.5), cloud = 0.0;
    for (int k = 0; k < 2; ++k) {
        float age = fract(fr.space.y / 5.0 + 0.5 * float(k)), a = turn - speed * 5.0 * (age - 0.5);
        cloud += (1.0 - abs(2.0 * age - 1.0)) * noise(vec3(vec2(cos(a), sin(a)) * (1.3 + 0.12 * r) * 2.6, r * 2.3 + 17.0 * float(k)));
    }
    cloud = mix(cloud, noise(vec3(r * 3.1, 4.2, 7.7)), 0.45);
    float heat = mix(9000.0, 34000.0, glow) * pow(DISC_IN / r, 0.75) * pow(max(1.0 - 0.9 * sqrt(DISC_IN / r), 0.0), 0.25) * 1.9;
    vec4 g = sampleRamp(RAMP_GAS, log(max(heat * shift, GAS_DULL) / GAS_DULL) / (GAS_DECADES * 2.302585));
    float thick = fade * (0.35 + 0.65 * cloud);
    return vec4(g.rgb * (g.w * shift * shift * (0.4 + 1.2 * cloud)), clamp(1.6 * thick * smoothstep(0.0, 0.25, glow), 0.0, 0.96));
}

// Adds the disc of a hole, front to back. `left`: what still gets through. Light goes around a hole in a plane, and there
// u = 1 / distance follows u'' = 3/2 u^2 - u over the angle. It can cross the disc in front of the hole, behind it, and once
// more after half a turn.
void addDisc(uint k, vec3 ray, inout vec3 light, inout float left) {
    float horizon = fr.hole[k].w, glow = fr.holeDisc[k].w;
    vec3 o = (fr.camPos.xyz - fr.hole[k].xyz) / horizon, axis = fr.holeDisc[k].xyz;
    float far = length(o);
    vec3 out_ = o / far, side = ray - out_ * dot(ray, out_);
    float s = max(length(side), 1e-5);
    if (dot(ray, out_) > 0.0 && far > DISC_OUT || far * s > DISC_OUT + 4.0) return;
    side /= s;
    float turn = atan(-dot(axis, out_), dot(axis, side)), u = 1.0 / far, du = -u * dot(ray, out_) / s, gone = 0.0;
    if (turn <= 0.0) turn += PI;
    const int STEPS = 22;
    for (int pass = 0; pass < 3; ++pass) {
        float goal = turn + PI * float(pass), dt = (goal - gone) / float(STEPS);
        for (int i = 0; i < STEPS; ++i) {
            du += 0.5 * dt * (1.5 * u * u - u);
            u += dt * du;
            du += 0.5 * dt * (1.5 * u * u - u);
            if (u >= 1.0 || u <= 0.0) return;  // fallen in, or on its way to the sky
        }
        gone = goal;
        vec3 at = out_ * cos(goal) + side * sin(goal), ahead = side * cos(goal) - out_ * sin(goal);
        vec4 c = discLight(axis, at, 1.0 / u, normalize(ahead - at * (du / u)), glow);
        light += left * c.a * c.rgb;
        left *= 1.0 - c.a;
    }
}

void main() {
    vec3 ray = viewRay(vUv * 2.0 - 1.0), sky = ray;
    vec4 gas = textureLod(sceneTex, vUv, 0.0);
    float gasZ = gas.a > 1e-3 ? textureLod(depthTex, vUv, 0.0).r / gas.a : 1e6;
    float open_ = 1.0, dots = 2.0 / (fr.camPos.w * fr.output_.y);
    vec3 color = vec3(0.0), halo = vec3(0.0);
    float left = 1.0;
    bool over = false;  // whether the gas is in already
    // From the nearest hole to the farthest, if there are several.
    bool done[MAX_HOLES] = bool[MAX_HOLES](false, false, false, false);
    for (uint n = 0u; n < MAX_HOLES; ++n) {
        uint k = MAX_HOLES;
        float nearest = 1e9;
        for (uint j = 0u; j < MAX_HOLES; ++j) {
            float z = dot(fr.hole[j].xyz - fr.camPos.xyz, fr.camForward.xyz);
            if (!done[j] && fr.hole[j].w > 0.0 && z > 0.0 && z < nearest) {
                nearest = z;
                k = j;
            }
        }
        if (k == MAX_HOLES) break;
        done[k] = true;
        vec3 to = fr.hole[k].xyz - fr.camPos.xyz, miss = to - ray * dot(to, ray);
        float b = length(miss), away = b / fr.hole[k].w;
        if (!over && gasZ < nearest) {
            color += left * gas.rgb;
            left *= 1.0 - gas.a;
            over = true;
        }
        if (fr.holeDisc[k].w > 0.0 && fr.mode.x == VIEW_THERMAL) {
            addDisc(k, ray, color, left);
            halo += vec3(0.55, 0.62, 0.85) * (fr.holeDisc[k].w * 0.35 / (1.0 + away * away * 0.05) * exp(-away * 0.05));
        }
        float wide = fwidth(away);
        left *= smoothstep(SHADOW - wide, SHADOW + wide, away);
        float turn = bending(max(away, SHADOW * 1.0002));
        sky = normalize(sky * cos(turn) + miss / max(b, 1e-9) * sin(turn));
    }
    if (!over) {
        color += left * gas.rgb;
        left *= 1.0 - gas.a;
    }
    float blur = max(length(dFdx(sky)), length(dFdy(sky)));
    if (fr.space.x > 0.0 && left > 0.004) color += skyAt(sky, blur, dots) * (left * fr.space.x);
    color += halo;
    if (frontsDrawn()) color = color * fr.shock.w + textureLod(frontTex, vUv, 0.0).rgb;
    if (fr.quality.z > 0.0 || frontsDrawn()) color += textureLod(bloomTex, vUv, 0.0).rgb * fr.output_.w;
    if (color == vec3(0.0)) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    outColor = vec4(shownAs(color, fr.mode.x != VIEW_THERMAL, gl_FragCoord.xy), 1.0);
}

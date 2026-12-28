// The glowing disc of what is on its last rounds around a black hole. The disc and its streaks are drawn. How bright it is
// comes from what the hole takes in, how it lies from the way the gas went around, and all of its light takes the way that
// the hole bends it. Needs render_common.glsl, look.glsl and grainTex from space_grain.comp.

// In horizons. Nearer than the first of them nothing goes around a hole any more, it falls in.
const float DISC_IN = 3.0, DISC_OUT = 14.0, PI = 3.14159265;

// How much brighter light gets that comes from `at`, `r` horizons out, going `way`: what comes toward the eye is brighter
// and bluer, and climbing out costs all of it some.
float shiftOf(vec3 axis, vec3 at, float r, vec3 way) {
    float fast = sqrt(0.5 / (r - 1.0)), toward = dot(cross(axis, at), -way);
    return sqrt((1.0 - fast * fast) * (1.0 - 1.0 / r)) / (1.0 - fast * toward);
}
vec3 discGlow(float kelvin) {
    vec4 g = sampleRamp(RAMP_GAS, log(max(kelvin, GAS_DULL) / GAS_DULL) / (GAS_DECADES * 2.302585));
    return g.rgb * g.w;
}
float heatOf(float r, float glow) { return mix(8000.0, 30000.0, glow) * pow(DISC_IN / r, 0.95); }

// Light of the disc where the path of a ray crosses it, at `r` times the place `at`, going `way`, and how opaque it is there.
// `wide`: how much of the disc a dot of the picture takes in, in horizons.
vec4 discLight(vec3 axis, vec3 at, float r, vec3 way, float glow, float wide) {
    if (r < DISC_IN - 0.3 || r > DISC_OUT) return vec4(0.0);
    vec3 x = normalize(cross(axis, vec3(0.137, 0.942, 0.305))), y = cross(axis, x);
    float turn = atan(dot(at, y), dot(at, x));
    // Streaks that the inside, being faster, draws out. Before they are too long, others have taken over.
    const float OFTEN = 0.21;
    float speed = 1.7 * pow(DISC_IN / r, 1.5), fine = log2(max(wide, 1e-4) * OFTEN * float(SPACE_GRAIN));
    vec4 streak = vec4(0.0);
    for (int k = 0; k < 2; ++k) {
        float age = fract(fr.space.y / 5.0 + 0.5 * float(k)), a = turn - speed * 5.0 * (age - 0.5), share = 1.0 - abs(2.0 * age - 1.0);
        vec3 p = vec3(cos(a) * 0.40, sin(a) * 0.40, r * OFTEN + 0.37 * float(k));
        streak += share * (0.6 * textureLod(grainTex, p, fine) + 0.4 * textureLod(grainTex, vec3(2.0 * p.xy, 3.0 * p.z), fine + 1.58));
    }
    float net = clamp((streak.g - 0.45) * 2.6 + 0.5, 0.0, 1.0), soft = clamp((streak.b - 0.5) * 2.4 + 0.5, 0.0, 1.0);
    float torn = r + 7.0 * (soft - 0.5) + 2.5 * (net - 0.5);  // its edge ends in shreds
    float there = smoothstep(DISC_IN - 0.2, DISC_IN + 0.5, r) * (1.0 - smoothstep(0.55 * DISC_OUT, 0.95 * DISC_OUT, torn));
    float shift = shiftOf(axis, at, r, way), bright = 0.12 + 0.75 * net + 1.70 * net * soft + 0.60 * exp(1.6 * (DISC_IN - r));
    vec3 light = discGlow(heatOf(r, glow) * shift * (0.72 + 0.50 * net)) * (shift * shift * bright);
    return vec4(light, there * smoothstep(0.0, 0.25, glow) * clamp(0.30 + 0.45 * soft + 0.60 * net, 0.0, 0.97));
}

// Adds the disc of a hole, front to back. `left`: what still gets through. Light goes around a hole in a plane, and there
// u = 1 / distance follows u'' = 3/2 u^2 - u over the angle. It can cross the disc in front of the hole and once more behind
// it. What has gone farther around is a ring as thin as a thread, see threadAt().
void addDisc(uint k, vec3 ray, float dots, inout vec3 light, inout float left) {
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
    for (int pass = 0; pass < 2; ++pass) {
        float goal = turn + PI * float(pass), dt = (goal - gone) / float(STEPS);
        for (int i = 0; i < STEPS; ++i) {
            du += 0.5 * dt * (1.5 * u * u - u);
            u += dt * du;
            du += 0.5 * dt * (1.5 * u * u - u);
            if (u >= 1.0 || u <= 0.0) return;  // fallen in, or on its way to the sky
        }
        gone = goal;
        vec3 at = out_ * cos(goal) + side * sin(goal), ahead = side * cos(goal) - out_ * sin(goal), way = normalize(ahead - at * (du / u));
        vec4 c = discLight(axis, at, 1.0 / u, way, glow, dots * far / max(abs(dot(way, axis)), 0.12) * (pass == 0 ? 1.0 : 6.0));
        light += left * c.a * c.rgb;
        left *= 1.0 - c.a;
    }
}

// The thread of light around the shadow, `away` horizons from the middle of it. `off`: which way that is, `wide`: how many
// horizons a dot of the picture takes in.
vec3 threadAt(uint k, float away, float wide, vec3 off, vec3 ray) {
    const float THICK = 0.022;
    float glow = fr.holeDisc[k].w, x = (away - 1.014 * SHADOW) / max(THICK, 0.8 * wide), round_ = dot(cross(fr.holeDisc[k].xyz, off), -ray);
    if (abs(x) > 3.0) return vec3(0.0);
    float shift = 0.72 / (1.0 - 0.42 * round_);
    return discGlow(heatOf(3.6, glow) * shift * 1.1) * (2.2 * shift * shift * smoothstep(0.0, 0.25, glow) * exp(-x * x) * min(THICK / max(0.8 * wide, 1e-6), 1.0));
}

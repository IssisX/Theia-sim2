// The glowing disc of what is on its last rounds around a black hole. The disc and its streaks are drawn. How bright it is
// comes from what the hole takes in, how it lies from the way the gas went around, and all of its light takes the way that
// the hole bends it. Needs space.glsl and lens.glsl.

// In horizons. Nearer than that nothing goes around a hole any more, it falls in.
const float DISC_IN = 3.0, PI = 3.14159265;
// How far from the hole light goes past that comes from the disc or belongs to the thread around the dark.
float discReach(uint k) { return max(fr.holeDisc[k].w > 0.0 ? length(fr.holeDisc[k].xyz) + 4.0 : 0.0, 4.0 * SHADOW); }

// How much brighter light gets that comes from `at`, `r` horizons out, going `way`: what comes toward the eye is brighter
// and bluer, and climbing out costs all of it some.
float beamed(vec3 axis, vec3 at, float r, vec3 way) {
    float fast = sqrt(0.5 / (r - 1.0)), toward = dot(cross(axis, at), -way);
    return sqrt((1.0 - fast * fast) * (1.0 - 1.0 / r)) / (1.0 - fast * toward);
}
vec3 discGlow(float kelvin) {
    vec4 g = sampleRamp(RAMP_GAS, log(max(kelvin, GAS_DULL) / GAS_DULL) / (GAS_DECADES * 2.302585));
    return g.rgb * g.w;
}
float heatOf(float r, float glow) { return mix(8000.0, 26000.0, glow) * pow(DISC_IN / r, 0.95); }

// Light of the disc where the path of a ray crosses it, at `r` times the place `at`, going `way`, and how opaque it is there.
// `end`: how far out the disc reaches, `wide`: how much of it a dot of the picture takes in from the hole outward, and around
// it, all in horizons. `whole`: 0 where it is too thin to be seen.
vec4 discLight(vec3 axis, float end, vec3 at, float r, vec3 way, float glow, vec2 wide, float whole) {
    // Behind the hole a dot takes in much of it. Two places on either side of its middle stand for all of that at the edge.
    float soft = 0.25 * wide.x / r, first = whole * smoothstep(DISC_IN - 0.25 - 0.5 * wide.x, DISC_IN + 0.35 + 0.5 * wide.x, r);
    vec2 last = r / vec2(1.0 + soft, max(1.0 - soft, 0.1));
    if (first <= 0.0 || last.x > end) return vec4(0.0);
    r = max(r, DISC_IN - 0.3);
    vec3 x = normalize(cross(axis, vec3(0.137, 0.942, 0.305))), y = cross(axis, x);
    float turn = atan(dot(at, y), dot(at, x)) + 1.6 * log(r);  // what moves outward lags behind
    // Long arcs and fine threads that the inside, being faster, draws out. Before they are too long, others have taken over.
    const float OFTEN = 0.20, LIFE = 6.0;
    float speed = 1.7 * pow(DISC_IN / r, 1.5), fine = log2(max(max(wide.x * OFTEN, wide.y * 0.13 / r), 1e-5) * float(SPACE_GRAIN));
    vec4 arcs = vec4(0.0), threads = vec4(0.0);
    for (int k = 0; k < 2; ++k) {
        float age = fract(fr.space.y / LIFE + 0.5 * float(k)), a = turn - speed * LIFE * (age - 0.5), share = 1.0 - abs(2.0 * age - 1.0);
        vec3 p = vec3(cos(a) * 0.13, sin(a) * 0.13, r * OFTEN + 0.37 * float(k));
        arcs += share * textureLod(grainTex, p, fine);
        threads += share * textureLod(grainTex, vec3(1.7 * p.xy, 3.7 * p.z), fine + 1.9);
    }
    float rings = textureLod(grainTex, vec3(0.31, 0.013 * fr.space.y, 0.085 * r), 0.0).b;
    float lit = clamp(0.5 + 1.5 * (rings - 0.5) + 2.0 * (arcs.b - 0.5), 0.0, 1.0);       // where there is more of it
    float net = clamp(0.5 + 1.3 * (arcs.g - 0.42) + 1.5 * (threads.g - 0.42) + 0.9 * (threads.a - 0.5), 0.0, 1.0);
    float far = smoothstep(DISC_IN, max(0.6 * end, DISC_IN + 1.0), r);  // near the hole all runs together
    last /= end;
    last = max(smoothstep(0.50, 0.95, last + 0.43 * (0.5 - lit) + 0.14 * (0.5 - net)), smoothstep(0.85, 1.0, last));  // its edge ends in shreds
    float there = first * (1.0 - 0.5 * (last.x + last.y));
    float shift = beamed(axis, at, r, way), bright = mix(0.75 + 0.35 * lit + 0.45 * net, (0.10 + 1.5 * lit) * (0.35 + 1.3 * net), 0.35 + 0.65 * far);
    vec3 light = discGlow(heatOf(r, glow) * shift * (0.84 + 0.22 * lit + 0.10 * net)) * (shift * shift * bright * (1.0 + 0.5 * exp(2.2 * (DISC_IN - r))));
    light /= 1.0 + 0.22 * max(light.r, light.b);
    return vec4(light, there * smoothstep(0.0, 0.25, glow) * clamp(mix(0.92, 0.10 + 0.75 * lit + 0.45 * net, far), 0.0, 0.97));
}

// Adds the disc of a hole, front to back. `left`: what still gets through. Light goes around a hole in a plane, and there
// u = 1 / distance follows u'' = 3/2 u^2 - u over the angle. It can cross the disc in front of the hole and once more behind
// it. What has gone farther around is a ring as thin as a thread, see threadAt(). `dots`: the angle between two dots of the
// picture, toward the hole and sideways, `plain`: what that is where nothing bends the light.
void addDisc(uint k, vec3 from, vec3 ray, vec2 dots, float plain, inout vec3 light, inout float left) {
    float horizon = fr.hole[k].w, glow = fr.holeDisc[k].w, end = length(fr.holeDisc[k].xyz);
    vec3 o = (from - fr.hole[k].xyz) / horizon, axis = fr.holeDisc[k].xyz / end;
    float far = length(o);
    if (glow <= 0.0 || end < DISC_IN || far <= 1.0) return;  // an eye inside of the horizon sees nothing of it
    vec3 out_ = o / far, side = ray - out_ * dot(ray, out_);
    float s = max(length(side), 1e-5);
    if (dot(ray, out_) > 0.0 && far > end || far * s > discReach(k)) return;
    side /= s;
    float up = dot(axis, out_), over = dot(axis, cross(out_, side)), turn = atan(-up, dot(axis, side)), u = 1.0 / far, gone = 0.0;
    if (turn <= 0.0) turn += PI;
    // `v`: how u changes when the ray turns a little toward the hole or away from it, `tilt`: how the place where its plane
    // meets the disc does when it turns sideways.
    float slow = sqrt(1.0 - min(u, 0.99)), du = -u * slow * dot(ray, out_) / s, v = 0.0, dv = u * slow / (s * s), tilt = up * over / (max(1.0 - over * over, 1e-3) * s);
    const int STEPS = 22;
    for (int pass = 0; pass < 2; ++pass) {
        float goal = turn + PI * float(pass), dt = (goal - gone) / float(STEPS);
        du += 0.5 * dt * u * (1.5 * u - 1.0);
        dv += 0.5 * dt * v * (3.0 * u - 1.0);
        // Light that has fallen in or is on its way to the sky stays there. Leaving at once would cost far more: a compiler makes 22
        // ways out of that, each with its own registers.
        for (int i = 0; i < STEPS; ++i) {
            u = clamp(u + dt * du, 0.0, 1.0);
            v += dt * dv;
            du += dt * u * (1.5 * u - 1.0);
            dv += dt * v * (3.0 * u - 1.0);
        }
        if (u >= 1.0 || u <= 0.0) return;
        du -= 0.5 * dt * u * (1.5 * u - 1.0);
        dv -= 0.5 * dt * v * (3.0 * u - 1.0);
        gone = goal;
        vec3 at = out_ * cos(goal) + side * sin(goal), ahead = side * cos(goal) - out_ * sin(goal), way = normalize(ahead - at * (du / u));
        vec2 wide = vec2(length(dots * vec2(v, du * tilt)) / (u * u), far * max(dots.x, dots.y) / max(abs(dot(way, axis)), 0.12));
        // An image that is squeezed thinner than a dot would be hit by some and missed by others.
        float whole = smoothstep(0.6, 2.0, max(end - DISC_IN, 4.0 * far * plain) / max(wide.x, 1e-6));
        vec4 c = discLight(axis, end, at, 1.0 / u, way, glow, wide, whole);
        light += left * c.a * c.rgb;
        left *= 1.0 - c.a;
    }
}

// Light around the shadow, `rim` horizons outside of it: a thread as thin as a hair, of what has gone around the hole at least
// once, and a haze of hot gas that is always there. So a hole is seen even before anything falls in. `off`: which way that is
// from the hole, `wide`: how many horizons a dot of the picture takes in, `ahead`: 1 toward the hole and -1 straight away from it.
vec3 threadAt(uint k, float rim, float ahead, float wide, vec3 off, vec3 ray) {
    const float THICK = 0.022;
    if (rim < -0.03 * SHADOW || rim > 3.0 * SHADOW) return vec3(0.0);
    float feeds = smoothstep(0.0, 0.25, fr.holeDisc[k].w), x = (rim - 0.014 * SHADOW) / max(THICK, 0.8 * wide), round_ = dot(cross(normalize(fr.holeDisc[k].xyz), off), -ray);
    float shift = 0.72 / (1.0 - 0.42 * round_), share = min(THICK / max(0.8 * wide, 1e-6), 1.0), near = SHADOW / (SHADOW + rim);
    vec3 hair = discGlow(heatOf(3.6, fr.holeDisc[k].w) * shift * 1.1) * (feeds * 2.2) + vec3(1.0, 0.60, 0.30) * ((1.0 - feeds) * 1.1);
    float haze = (1.0 - 0.7 * feeds) * near * near * near * (1.0 - smoothstep(SHADOW, 3.0 * SHADOW, rim)) * smoothstep(-1.0, 1.0, x) * (0.5 + 0.5 * ahead);
    float clouds = 0.6 + 0.8 * textureLod(grainTex, vec3(0.16 * off.xy + 0.013 * fr.space.y, 0.16 * off.z + 0.05 * near), 0.0).b;
    return shift * shift * (hair * (share * exp(-x * x)) + vec3(1.0, 0.46, 0.17) * (0.17 * haze * clouds));
}

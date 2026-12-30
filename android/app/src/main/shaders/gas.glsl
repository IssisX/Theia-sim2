// A particle of a star's gas as it is seen, in `splat[]`. gas_order.comp works it out, gas.vert makes a quad of it. Needs fit.glsl.
struct Splat {
    vec3 at;        // where it is seen
    float tau;      // optical depth through its middle
    vec4 arms;      // how far its quad reaches there, to the right and up, along each of its two sides
    vec3 light;
    float size;     // its radius. Negative: something ends within its middle, so that hides nothing, see gas_core.vert
    vec2 shade;     // from the middle of a black hole's shadow to it, in radii of that
    float shadeOf;  // and how much each length beside it adds to that
    uint calm;      // how far it belongs to a star that is whole, and how far that shows its outside there
};
// Of sparks, see spark.vert, `arms` are one dot along the way that they are drawn out and one across that, `size` is their radius in dots,
// `tau` how many dots their middle goes to each side while the picture is exposed, and `calm` a float: how much of the gas is sparks.

// Which way a spark goes in the picture, 1 long, and how fast. Gas that flies past a black hole goes as one, and what is seen of it is how it
// is pulled apart. Gas around the hole streams along its way. So it goes by whichever of the two it is slower to.
vec3 sparkWay(RenderParticle p, vec3 rel, float z) {
    vec3 goes_ = wayOf(p) * unpackHalf2x16(p.attr.x).y, one = goes_ - fr.sparkFrom.xyz, two = goes_ - fr.sparkBy.xyz;
    float a = dot(one, one), b = dot(two, two);
    vec3 fast = mix(one, two, a * a / max(a * a + b * b, 1e-20));
    vec2 aside = vec2(dot(rel, fr.camRight.xyz), dot(rel, fr.camUp.xyz)), moves = vec2(dot(fast, fr.camRight.xyz), dot(fast, fr.camUp.xyz)) - aside * (dot(fast, fr.camForward.xyz) / z);
    float goes = length(moves);
    return goes > 1e-9 ? vec3(moves / goes, goes) : vec3(1.0, 0.0, 0.0);
}

// The fragment stage takes SPLAT_CUTOFF off the opacity, and the quad ends exactly where nothing is left: this much of the radius.
float quadReach(float tau) { return sqrt(max(1.0 - pow(tau / SPLAT_CUTOFF, -1.0 / 6.0), 0.0)); }

// Where a particle is between the nearest and the farthest there can be, 1 to 0.
float nearness(float z) { return 1.0 - clamp(log(max(z, fr.range.x) / fr.range.x) * fr.range.z, 0.0, 1.0); }
// So far from its middle, as a share of its radius, hardly anything of what is behind it comes through (1 in 3,000).
float coreReach(float tau) { return sqrt(max(1.0 - pow(8.0 / tau, 1.0 / 6.0), 0.0)); }

// How one looks past the middle of a star around one of its particles. The rim of a star that is bent is no circle, and what changes evenly
// over a quad cannot follow it. So there it is the circle that lies against it next to the particle.
struct Aside {
    vec3 one, two, on;  // aside, aside, and on to that middle, in the space where the star is still round. As long as makes the way there 1
    float far, wide;    // how far away that is, squared, in radii of its disc, and that radius
    vec2 off;           // to the middle of that circle, for each step on
    float more;         // how much farther aside it is as if it was the disc of a star that is round
    float flat_;        // how much larger it is than its distance from the middle of the star
    float firm;         // how sure it is that there is a rim, see outlineBy()
};
// The edge of a star that is cut open and bent: the ball that lies against it next to a particle that is that `way` from its middle.
// `along`: the way that edge goes there. Its middle, its radius.
vec4 edgeOf(uint o, vec3 way, vec3 along, float rim) {
    const float TURN = 0.15;
    vec3 up = cos(TURN) * way, side = sin(TURN) * along, here = rim * reachOf(o, way) * way;
    vec3 next = (rim * reachOf(o, up + side)) * (up + side), before = (rim * reachOf(o, up - side)) * (up - side), chord = next - before;
    vec3 out_ = normalize(way * dot(chord, along) - along * dot(chord, way));
    float high = dot(here - 0.5 * (next + before), out_), bend = clamp(2.0 * high / (0.25 * dot(chord, chord) + high * high), 0.3 / rim, 3.0 / rim);
    return vec4(here - out_ / bend, 1.0 / bend);
}
// How far aside a place `wide` radii of its disc beside the middle is, for each step on.
float asideAt(float wide, float far) { return wide / sqrt(far - wide * wide); }
Aside asideOf(uint o, uint star, RenderParticle p) {
    vec3 eye = toHome(o, fr.camPos.xyz - fit[o].xyz);
    float rim = fr.starLook[star].z;
    bool bent = fit[o + 13u].w > 0.0, edge = bent && onCut(p.posH.xyz, p.posH.w);  // where it is cut open that is what shows
    if (edge) {
        vec3 rel = p.posH.xyz - fit[o].xyz, way = normalize(ownWay(star, toHome(o, rel))), along = ownWay(star, toHome(o, vec3(1e-6 - rel.y, rel.x, 0.0)));
        vec4 ball = edgeOf(o, way, normalize(along - way * dot(along, way)), rim);
        eye -= ownWay(star, ball.xyz);
        rim = ball.w;
    }
    float dist = length(eye), far = dist * dist / (rim * rim);
    vec3 on = -eye / dist, one = normalize(abs(on.z) < 0.7 ? vec3(on.y, -on.x, 0.0) : vec3(0.0, on.z, -on.y)), two = cross(on, one);
    Aside a = Aside(one / dist, two / dist, on / dist, far, rim, vec2(0.0), 1.0, 1.0, 1.0);
    if (!bent || edge) return a;
    vec3 ray = toHome(o, p.posH.xyz - fr.camPos.xyz), from = fit[o + 7u].xyz, x = cross(fit[o + 9u].xyz, from), y = cross(fit[o + 10u].xyz, from);
    vec3 one_ = ownWay(star, one), two_ = ownWay(star, two);
    mat2 turned = mat2(dot(one_, x), dot(one_, y), dot(two_, x), dot(two_, y));  // to what outlineBy() wants
    float ahead = max(dot(ray, on), 1e-3 * dist);
    vec2 at = vec2(dot(ray, one), dot(ray, two)) / ahead;
    float away = length(at);
    at = away > 1e-6 ? at / away : vec2(1.0, 0.0);
    vec2 here = outlineBy(o, turned * at).xy;
    a.firm = here.y;
    if (far < max(1.1, 1.6 * here.x * here.x)) {
        a.more = 1.0 / here.x;
        return a;
    }
    float ends = asideAt(here.x, far), size = 1.6 * p.posH.w * fit[o + 1u].w / ahead;
    a.more = 1.0 / (ends * sqrt(far - 1.0));
    if (away > 0.5 * ends) {
        float turn = clamp(size / away, 0.07, 0.5);
        vec2 up = at * cos(turn), side = vec2(-at.y, at.x) * sin(turn), next = up + side, before = up - side;
        next *= asideAt(min(outlineBy(o, turned * next).x, 0.8 * sqrt(far)), far);
        before *= asideAt(min(outlineBy(o, turned * before).x, 0.8 * sqrt(far)), far);
        vec2 chord = next - before, out_ = vec2(chord.y, -chord.x) / max(length(chord), 1e-9);
        float high = dot(at * ends - 0.5 * (next + before), out_), bend = 2.0 * high / (0.25 * dot(chord, chord) + high * high);
        // It has to have room for all of the particle.
        bend = clamp(bend, 0.25 / ends, max(1.7 / (max(ends - away, 0.0) + size), 0.3 / ends));
        a.off = at * ends - out_ / bend;
        a.more = bend / sqrt(far - 1.0);
        a.flat_ = 1.0 / (bend * ends);
    }
    return a;
}
// Which way one looks past it `beside` that particle at `p`: aside, aside, on. And how far above the plane of a cut that is.
vec4 lookPast(Aside a, uint o, vec3 p, vec3 beside) {
    vec3 ray = toHome(o, p - fr.camPos.xyz + beside);
    float on = dot(ray, a.on);
    return vec4((vec2(dot(ray, a.one), dot(ray, a.two)) - a.off * on) * a.more, on, aboveCut(p + beside));
}
// How far away a star is, squared, in radii of its disc, and how sharp that ends.
vec2 discOf(Aside a, uint o, float pixel) { return vec2(a.far, 3.6 * a.wide * a.flat_ / (pixel * fit[o + 1u].w)); }

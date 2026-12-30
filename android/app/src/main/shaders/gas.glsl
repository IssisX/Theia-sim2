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

// The fragment stage takes SPLAT_CUTOFF off the opacity, and the quad ends exactly where nothing is left: this much of the radius.
float quadReach(float tau) { return sqrt(max(1.0 - pow(tau / SPLAT_CUTOFF, -1.0 / 6.0), 0.0)); }

// Where a particle is between the nearest and the farthest there can be, 1 to 0.
float nearness(float z) { return 1.0 - clamp(log(max(z, fr.range.x) / fr.range.x) * fr.range.z, 0.0, 1.0); }
// So far from its middle, as a share of its radius, hardly anything of what is behind it comes through (1 in 3,000).
float coreReach(float tau) { return sqrt(max(1.0 - pow(8.0 / tau, 1.0 / 6.0), 0.0)); }

// Which way one looks past the middle of a star `beside` a particle of it at `p`, as if it was still round: aside, aside, on. And how
// far above the plane of a cut that is.
vec4 lookPast(uint o, vec3 p, vec3 beside) {
    vec3 eye = toHome(o, fr.camPos.xyz - fit[o].xyz), on = -normalize(eye);
    vec3 one = normalize(abs(on.z) < 0.7 ? vec3(on.y, -on.x, 0.0) : vec3(0.0, on.z, -on.y));
    vec3 ray = toHome(o, p - fr.camPos.xyz + beside) / length(eye);
    return vec4(dot(ray, one), dot(ray, cross(on, one)), dot(ray, on), aboveCut(p + beside));
}
// How far away a star is, squared, in radii of its disc, and how sharp that ends.
vec2 discOf(uint o, uint star, float pixel) {
    vec3 eye = toHome(o, fr.camPos.xyz - fit[o].xyz);
    float rim = fr.starLook[star].z;
    return vec2(dot(eye, eye) / (rim * rim), 3.6 * rim / (pixel * fit[o + 1u].w));
}

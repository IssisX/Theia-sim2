// Stars as star_fit.comp has found them, STAR_VECS each:
// 0       the middle, and how whole it is
// 1 to 3  the way back to where matter was at first, a row each, and how much shorter that makes things, how far in front of the
//         eye the star is, and how much a black hole before it stretches it
// 4 to 6  where its middle is seen, how a black hole stretches it there (undone, two rows), and where what is left of it is seen
// 7 to 10 how one looks past it, as if it was still round: its middle to the eye, and how large a dot is there; where each step ahead
//         of the eye leads in the middle of the picture, and by how much more to the right and down, with how far up that goes in the
//         scene. In its radii, turned its own way
// 11      where its disc ends, its radius, if all of its gas is drawn in larger dots 2 to the power of k, else 0, see
//         gas_wide.frag
// 12      the side of it that no other star has struck yet: which way from its middle, turned its own way, and from how far along that
#ifndef FIT_BINDING
#define FIT_BINDING 8
#endif
layout(std430, set = 0, binding = FIT_BINDING) readonly buffer FitBlock { vec4 fit[]; };
float starDepth(uint k) { return fit[k * STAR_VECS + 2u].w; }
const float STAR_REACH = 2.5;  // radii from its middle within which all of a star is that is drawn out, but still whole
// How much of its air and its arcs a star still has. While it melts or is torn its gas lets go of its rim early, see gas.vert, and
// where that has gone the air would be a bare ring.
float airLeft(uint o) { return smoothstep(0.5, 1.0, fit[o].w); }
// The same one way from its middle, `side` being that number 12. Where another star has struck there is no rim that air could lie on.
float airLeft(vec4 side, vec3 way) { return smoothstep(-0.4, 0.0, dot(way, side.xyz) - side.w); }
// How far behind the first star such a depth is, in the distance of that. A small number near by: squares and cubes of it still tell in 16
// bits how the depths in one dot differ.
float starFar() { return max(abs(starDepth(0u)), 1e-3); }
float behindStar(float depth) { return min(depth / starFar() - 1.0, 20.0); }
vec3 toHome(uint o, vec3 v) { return vec3(dot(fit[o + 1u].xyz, v), dot(fit[o + 2u].xyz, v), dot(fit[o + 3u].xyz, v)); }

// How a ray from the `eye` that goes `ahead` passes a star.
struct Past {
    vec3 ray, off;  // where it goes, and from the middle of the star to where it is nearest to that
    float b;        // how far that is
    float along;    // and how far from the eye
    float far;      // length of `ahead`: how long a step ahead of the eye is there
};
Past pastStar(vec3 eye, vec3 ahead) {
    Past p;
    p.far = length(ahead);
    p.ray = ahead / p.far;
    p.along = -dot(eye, p.ray);
    p.off = eye + p.ray * p.along;
    p.b = length(p.off);
    return p;
}

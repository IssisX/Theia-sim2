// Stars as star_fit.comp has found them, STAR_VECS each:
// 0       the middle, and how whole it is
// 1 to 3  the way back to where matter was at first, a row each, and how much shorter that makes things, how far in front of the
//         eye the star is, and how much a black hole before it stretches it
// 4 to 6  where its middle is seen, how a black hole stretches it there (undone, two rows), and where what is left of it is seen. With the
//         first how far it reaches toward the eye, see bent.glsl
// 7 to 10 how one looks past it, as if it was still round: its middle to the eye, and how large a dot is there; where each step ahead
//         of the eye leads in the middle of the picture, and by how much more to the right and down, with how far up that goes in the
//         scene. In its radii, turned its own way
// 11      where its disc ends, its radius, if all of its gas is drawn in larger dots 2 to the power of k, else 0, see
//         gas_wide.frag
// 12      the side of it that no other star has struck yet: which way from its middle, turned its own way, and from how far along that
// 13      how to tell which way from its middle a place on the picture is, and if it is bent at all, else 0
// 14 to 21  how it is bent, see bent.glsl
// from 22  the rim of the disc of a star that is bent as this eye sees it, at OUTLINE places around it, see outlineBy()
// Behind all of them: how many sparks each particle gets where the gas has spread out far, see spark_count.comp
#include "bent.glsl"
#ifndef FIT_BINDING
#define FIT_BINDING 8
#endif
layout(std430, set = 0, binding = FIT_BINDING) readonly buffer FitBlock { vec4 fit[]; };
float starDepth(uint k) { return fit[k * STAR_VECS + 2u].w; }
const float STAR_REACH = 2.5;  // radii from its middle within which all of a star is that is drawn out, but still whole
// How much of its air a star still has. While it melts or is torn its gas lets go of its rim early, see gas.vert, and
// where that has gone the air would be a bare ring.
float airLeft(uint o) { return smoothstep(0.5, 1.0, fit[o].w); }
// The same one way from its middle, `side` being that number 12. Where another star has struck there is no rim that air could lie on.
float airLeft(vec4 side, vec3 way) { return smoothstep(-0.4, 0.0, dot(way, side.xyz) - side.w); }
// How far behind the first star such a depth is, in the distance of that. A small number near by: squares and cubes of it still tell in 16
// bits how the depths in one dot differ.
float starFar() { return max(abs(starDepth(0u)), 1e-3); }
float behindStar(float depth) { return min(depth / starFar() - 1.0, 20.0); }
vec3 toHome(uint o, vec3 v) { return vec3(dot(fit[o + 1u].xyz, v), dot(fit[o + 2u].xyz, v), dot(fit[o + 3u].xyz, v)); }

// How far a star reaches that way, see bent.glsl.
float reachOf(uint o, vec3 way) {
    if (fit[o + 13u].w <= 0.0) return 1.0;
    return bentBy(vec4[8](fit[o + 14u], fit[o + 15u], fit[o + 16u], fit[o + 17u], fit[o + 18u], fit[o + 19u], fit[o + 20u], fit[o + 21u]), way);
}
// Where the rim of its disc is as this eye sees it, as a share of where it would be if the star was an egg, x. How sure it is that there
// is one, y: 0 where gas goes on beyond that. How much nearer to the eye than the middle of the star it is, as a share of its radius, z: a
// star that is bent may lean. And where that of the shape is, w, which is close to x. `way`: from the middle to there on the picture, see
// outlineAt(). However long.
vec4 outlineBy(uint o, vec2 way) {
    float turn = turnOf(way), on = fract(turn);
    uint n = uint(turn);
    vec4 before = fit[o + 22u + (n + OUTLINE - 1u) % OUTLINE], here = fit[o + 22u + n], next = fit[o + 22u + (n + 1u) % OUTLINE];
    return 0.5 * (before + here) + on * (here - before + on * (0.5 * (before + next) - here));  // a smooth curve
}
// `at`: a place from the middle of the picture, as fromMiddle() has it.
vec4 outlineAt(uint o, vec2 at) {
    vec4 to = fit[o + 13u];
    return to.w > 0.0 ? outlineBy(o, vec2(to.x + to.y * at.y, to.z - to.y * at.x)) : vec4(1.0, 1.0, 0.0, 1.0);
}

// How a ray from the `eye` that goes `ahead` passes a star.
struct Past {
    vec3 ray, off;  // where it goes, and from the middle of the star to where it is nearest to that
    float b;        // how far that is, as a share of `wide`
    float wide;     // how far out the rim of its disc is there, see outlineAt()
    float firm;     // and how sure that is
    float lean;     // and how much nearer to the eye than the middle
    float inner;    // where the rim of its shape is, as a share of that
    float along;    // and how far from the eye
    float far;      // length of `ahead`: how long a step ahead of the eye is there
};
Past pastStar(vec3 eye, vec3 ahead, vec4 rim) {
    Past p;
    p.far = length(ahead);
    p.ray = ahead / p.far;
    p.along = -dot(eye, p.ray);
    p.off = eye + p.ray * p.along;
    p.wide = rim.x;
    p.firm = rim.y;
    p.lean = rim.z;
    p.inner = rim.w / rim.x;
    p.b = length(p.off) / rim.x;
    return p;
}
// How far from the eye the middle is between the near and the far side of a star there. `rim`: where its disc ends.
float middleOf(Past p, float rim) { return p.along - p.lean * min(p.b * p.b / (rim * rim), 1.0); }

// Stars as star_fit.comp has found them, STAR_VECS each: the middle and how whole it is. The way back to where matter was at
// first, a row each, with how much shorter that makes things, how far in front of the eye it is, and how much a black hole
// before it stretches it. Where its middle is seen, how a black hole stretches it there, and where what is left of it is seen.
layout(std430, set = 0, binding = 8) readonly buffer FitBlock { vec4 fit[]; };
float starDepth(uint k) { return fit[k * STAR_VECS + 2u].w; }
vec3 toHome(uint o, vec3 v) { return vec3(dot(fit[o + 1u].xyz, v), dot(fit[o + 2u].xyz, v), dot(fit[o + 3u].xyz, v)); }

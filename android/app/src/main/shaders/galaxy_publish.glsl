// Writes particles of galaxies from either source. attr.x: speed. y: light of new stars, see packShine(), and in the upper half
// how far from the middle of its galaxy it was at first. z: which part of which galaxy. w: how many of its stars to draw, see
// galaxy_stars.comp.
#include "particle.glsl"
#include "galaxy_light.glsl"
layout(std430, set = 0, binding = 1) buffer OutBlock { RenderParticle outp[]; };
layout(std430, set = 0, binding = 5) buffer DrawBlock { uint drawArgs[]; };
layout(std430, set = 0, binding = 10) readonly buffer HomeBlock { uvec2 home[]; };

void publishGalaxy(uint i, vec3 p, float h, vec3 v, uint mat, uint shine) {
    RenderParticle q;
    q.posH = vec4(p, h);
    q.attr = uvec4(packHalf2x16(vec2(length(v), 0.0)), shine | (home[i].x << 16), mat, 0u);
    outp[i] = q;
    vec2 wanted = min(starsOf(q), float(mostStars()));
    uint sum = uint(ceil(wanted.x)) + uint(ceil(wanted.y));
    if (sum > 0u) atomicAdd(drawArgs[GALAXY_ARGS + 4u], sum);
}

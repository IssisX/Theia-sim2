// How bright a galaxy is, for galaxy_stars.comp, which finds out how many stars to draw, and galaxy_star.vert, which draws them.
//
// A particle stands for a million stars and more. The picture shows some of them, each as a sharp point, and all points of a kind are
// about as bright. So the light of a particle decides how many of them it gets, and the nearer the eye comes, the more there are.
#include "galaxy.h"
#include "galaxy_shine.glsl"
#include "galaxy_night.glsl"

const uint STAR_BITS = 18u;       // of a word for the particle, the rest says which of its stars
const uint GLOWING = 8192u;       // from there on they are gas that glows
const float BULGE_LIGHT = 0.75;   // the oldest ones have burnt out
const vec2 KNOTS = vec2(4.0, 30.0);  // newborn stars and the gas that glows around them stand closely together: so many times fewer points, each brighter by that

// Most stars of one particle. On Earth the eye is in the middle of them, and has to do with fewer particles.
uint mostStars() { return uint(mix(64.0, 512.0, fr.ground.w)); }
bool data() { return fr.mode.x != VIEW_THERMAL; }
uint partOf(RenderParticle p) { return p.attr.z & 3u; }
uint galaxyOf(RenderParticle p) { return (p.attr.z >> GALAXY_WHICH) & 3u; }

// Dots of the picture that something spans there which is as long as the unit, so far ahead of the eye.
float dotsAt(float z) { return 0.5 * fr.camPos.w * fr.target.y / z; }

// So many stars of a particle are to be seen, before the picture runs out of them: x: old ones, or in gas young ones, y: glowing gas.
vec2 starsOf(RenderParticle p) {
    vec3 rel = p.posH.xyz - fr.camPos.xyz;
    float z = dot(rel, fr.camForward.xyz), far = 3.0 * p.posH.w;
    if (z < fr.range.x) return vec2(0.0);
    vec2 half_ = vec2(fr.camRight.w, 1.0) / fr.camPos.w;  // tangent of the half angles
    vec2 at = vec2(dot(rel, fr.camRight.xyz), -dot(rel, fr.camUp.xyz)) + vec2(fr.camUp.w, fr.camForward.w) * half_ * z;
    if (any(greaterThan(abs(at), half_ * z + far * sqrt(1.0 + half_ * half_)))) return vec2(0.0);
    float dots = dotsAt(z), light = fr.starlight.x * dots * dots * farEnough(rel);
    uint part_ = partOf(p);
    if (data()) return vec2(part_ == GALAXY_DARK ? (fr.mode.x == VIEW_MATERIAL ? 1.0 : 0.0) : 0.5 * light * (part_ == GALAXY_GAS ? fr.sortMass.x : fr.sortMass.y), 0.0);
    if (part_ == GALAXY_DARK) return vec2(0.0);
    if (part_ != GALAXY_GAS) return vec2(light * fr.sortMass.y * (part_ == GALAXY_BULGE ? BULGE_LIGHT : 1.0), 0.0);
    return light * fr.sortMass.x * unpackShine(p.attr.y & 0xFFFFu) * vec2(fr.phaseColor[LIGHT_OF_NEW].w, fr.phaseColor[LIGHT_OF_GAS].w) / KNOTS;
}

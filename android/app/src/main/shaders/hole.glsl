// A black hole: the dark that no light comes back from, the disc of what is on its last rounds and the thread of light around it.
// HOLES: how many there are at most, see past_holes.glsl.
#include "space.glsl"
#include "lens.glsl"
#include "past_holes.glsl"
#include "disc.glsl"
layout(location = 0) out vec4 outColor;

void main() {
    uint k = pc.which;
    float dots = dotAngle();
    Light l = lightFrom(viewRay(gl_FragCoord.xy * pc.texel * 2.0 - 1.0));
#if HOLES > 1
    for (uint i = 0u; i < k; ++i) goOn(i, passing(i, l), l);
#endif
    Passing p = passing(k, l);
    float rim = outside(p.here, p.ahead, p.beside), wide = max(fwidth(rim), 1e-4);
    vec2 spread = vec2(dots);  // the angle between two dots, toward the hole and sideways. One before it has changed that
    vec3 miss = p.miss / max(p.near, 1e-9), light = vec3(0.0);
#if HOLES > 1
    vec3 across = dFdx(p.miss), below = dFdy(p.miss);
    if (fr.hole[1].w > 0.0 && p.ahead > 0.5) {
        float toward = length(vec2(dot(across, miss), dot(below, miss)));
        spread = vec2(toward, sqrt(max(dot(across, across) + dot(below, below) - toward * toward, 0.0))) / max(p.along, 1e-6);
    }
#endif
    float left = 1.0;
    if (fr.mode.x == VIEW_THERMAL) {  // the eye can be in the middle of it, with some of it behind
        if (fr.holeDisc[k].w > 0.0) addDisc(k, fr.hole[k].xyz - p.to, p.aim, spread, dots, light, left);
        light += left * threadAt(k, rim, p.ahead, wide, -miss, p.aim);
    }
    outColor = vec4(light, 1.0 - left * smoothstep(-wide, wide, rim));
}

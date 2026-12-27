#extension GL_GOOGLE_include_directive : require
#include "render_types.h"
layout(std140, set = 0, binding = 0) uniform FrameBlock { FrameUniforms fr; };

const float SPLAT_CUTOFF = 0.0015;  // opacity below which a splat fragment is dropped

vec3 toLinear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c)); }
// Without what is no number. A phone's GPU rounds more loosely than others, and one such dot, blurred, blackens the picture.
vec3 whole(vec3 c) { return mix(c, vec3(0.0), equal(floatBitsToUint(c) & 0x7F800000u, uvec3(0x7F800000u))); }
vec3 toDisplay(vec3 c) { return mix(c * 12.92, 1.055 * pow(max(c, 0.0), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c)); }

// World-space direction through a pixel given in normalized device coordinates.
vec3 viewRay(vec2 ndc) {
    vec2 p = ndc - vec2(fr.camUp.w, fr.camForward.w);
    return normalize(fr.camForward.xyz + fr.camRight.xyz * (p.x * fr.camRight.w / fr.camPos.w) -
                     fr.camUp.xyz * (p.y / fr.camPos.w));
}

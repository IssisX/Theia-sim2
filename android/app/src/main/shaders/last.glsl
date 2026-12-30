// The last step of a scene with stars: the sky behind all else, whose light black holes bend, the shine around what is bright, and
// what the display makes of it. HOLES: how many there are at most, see past_holes.glsl.
#include "space.glsl"
#include "lens.glsl"
#include "sky.glsl"
#include "tone.glsl"
#if HOLES > 0
#include "past_holes.glsl"
#endif
layout(set = 1, binding = 3) uniform sampler2D bloomTex;
layout(set = 1, binding = 4) uniform sampler2D nearTex;    // all that is in front of the sky
layout(set = 1, binding = 5) uniform samplerCube skyTex;   // see space_sky.comp
layout(location = 0) out vec4 outColor;

// `way`: into which the light at a dot of the picture came from, `blur`: how much of the sky that dot takes in, as an angle,
// `dots`: how much it would without black holes.
vec3 skyAt(vec3 way, float blur, float dots) {
    blur = clamp(blur, dots, 40.0 * dots);
    vec3 band = textureLod(skyTex, way, log2(blur * 0.5 * float(SPACE_SKY))).rgb;
    float crowd = min(dot(band, vec3(2.2)), 1.0), sharp = 1.0 / blur, wide = 2.0 * sharp / (fr.camPos.w * fr.output_.y), fine = wide * wide;
    Side s = sideOf(way);
    return band * 0.75 + starsAt(s, 15.0, 0.34, 7.0, sharp, fine) + 0.45 * starsAt(s, 53.0, 0.30, 6.0, sharp, fine) +
           (0.16 + 0.20 * crowd) * starsAt(s, 171.0, 0.16 + 0.60 * crowd, 4.0, sharp, fine) +
           0.30 * crowd * starsAt(s, 611.0, 0.75 * crowd, 3.0, sharp, fine);
}

void main() {
    vec2 uv = placeOf(gl_FragCoord.xy);
    vec4 near = texelFetch(nearTex, ivec2(gl_FragCoord.xy), 0);
    vec3 color = near.rgb, way = viewRay(uv * 2.0 - 1.0);
    float dots = dotAngle(), blur = dots, left = 1.0 - near.a;
#if HOLES > 0
    Light l = lightFrom(way);
    for (uint k = 0u; k < HOLES && fr.hole[k].w > 0.0; ++k) goOn(k, passing(k, l), l);
    way = l.way;
    blur = max(max(length(dFdx(way)), length(dFdy(way))), 1e-7);
#endif
    if (left > 0.004) color += skyAt(way, blur, dots) * (left * fr.space.x);
    if (fr.quality.z > 0.0) color += textureLod(bloomTex, uv, 0.0).rgb * fr.output_.w;
    if (color == vec3(0.0)) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }
    outColor = vec4(shownAs(color, vec3(0.0), fr.mode.x != VIEW_THERMAL, gl_FragCoord.xy), 1.0);
}

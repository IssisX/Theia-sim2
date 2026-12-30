#include "particle.glsl"
#include "balls.glsl"
#include "lens.glsl"
layout(set = 1, binding = 0) uniform sampler2D sceneTex;
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(set = 1, binding = 8) uniform sampler2D sparkTex;  // only among stars, see spark.frag
layout(set = 1, binding = 9) uniform sampler2D sparkDepthTex;

// How much of an overlay at view depth z survives the matter in front of it.
float visibility(float z) {
    vec2 uv = gl_FragCoord.xy / fr.output_.xy;
    if (cutOpen()) {  // the face of a cut hides what lies in its plane, or the two would flicker through each other
        vec3 ray = viewRay(uv * 2.0 - 1.0);
        float above = aboveCut(fr.camPos.xyz + ray * (z / dot(ray, fr.camForward.xyz)));
        z += 0.01 * z * (1.0 - smoothstep(0.002, 0.004, abs(above) / z));
    }
    float balls = 1.0, splats = 1.0;
    if (fr.quality.y < 1.0 && z * ballDepth(uv) > fr.range.x) balls = 0.0;
    if (fr.quality.y > 0.0) {
        float opacity = textureLod(sceneTex, uv, 0.0).a;
        if (opacity >= 1e-3 && z > textureLod(depthTex, uv, 0.0).r / opacity) splats = 1.0 - opacity;
    }
    float free = mix(balls, splats, fr.quality.y);
    if ((fr.mode.y & LOOK_SPACE) != 0u) {
        float spark = textureLod(sparkTex, uv, 0.0).a;
        if (spark >= 1e-3 && z > textureLod(sparkDepthTex, uv, 0.0).r / spark) free *= 1.0 - spark;
    }
    for (uint k = 0u; k < uint(fr.gas.w); ++k) {  // planets beside stars
        if (globeDepth(k) <= 0.0) continue;
        vec3 way, miss = pastGlobe(k, viewRay(uv * 2.0 - 1.0), way);
        float deep = 1.0 - dot(miss, miss);
        if (deep > 0.0 && fr.globeLook[k].w < 1.5 && z > dot(fr.globe[k].xyz + fr.globe[k].w * drawnOut(k, miss - way * sqrt(deep)) - fr.camPos.xyz, fr.camForward.xyz)) free = 0.0;
    }
    return free;
}

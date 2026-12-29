#version 460
// A planet beside stars. pc.which: FIRST where there is gas behind it, which is drawn after it.
#include "space.glsl"
#include "lens.glsl"
#include "globe.glsl"
layout(location = 0) flat in uint vPlanet;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 uv = placeOf(gl_FragCoord.xy);
    vec3 way, miss = pastGlobe(vPlanet, viewRay(uv * 2.0 - 1.0), way);
    float size = max(max(length(dFdx(miss)), length(dFdy(miss))), 1e-5);  // how far apart two dots are there
    if (length(miss) > GLOBE_REACH + globeCloud(vPlanet) + size) discard;
    vec2 gas = gasHere(uv);
    if ((gas.x > 0.0 && gas.y > globeDepth(vPlanet)) != (pc.which == FIRST)) discard;
    outColor = globeAt(vPlanet, miss, way, size);
}

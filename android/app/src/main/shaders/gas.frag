#version 460
#include "gas_light.glsl"
layout(location = 0) out vec4 outColor;   // premultiplied HDR radiance, opacity
layout(location = 1) out vec4 outDepth;   // premultiplied view depth, and that of behindStar() squared and cubed (alpha only drives the blend)
layout(location = 2) out vec4 outHome;    // premultiplied, where in its star it was at first

void main() {
    vec3 light;
    vec2 away = besideDisc(vRay, vRim.x);
    float alpha = gasHere(away, endsHere(away), light);
    outColor = vec4(light * alpha, alpha);
    outDepth = vec4(vec3(vHome.w, vMore.w * vMore.w * vec2(1.0, vMore.w)) * alpha, alpha);
    outHome = vec4(vHome.xyz * alpha, alpha);
}

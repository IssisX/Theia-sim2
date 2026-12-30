#version 460
// The last step of a scene of galaxies: what the display makes of the light of their stars.
#include "render_common.glsl"
#include "tone.glsl"
layout(set = 1, binding = 2) uniform sampler2D lightTex;
layout(set = 1, binding = 3) uniform sampler2D glowTex;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 color = texelFetch(lightTex, ivec2(gl_FragCoord.xy), 0).rgb;
    float fuzzy = fr.quality.z;
    if (fuzzy > 0.0) color = color * (1.0 - 0.85 * fuzzy) + textureLod(glowTex, gl_FragCoord.xy * fr.target.zw, 0.0).rgb * (0.30 * fuzzy);
    bool data = fr.mode.x != VIEW_THERMAL;
    if (data) {  // where many stars are in one dot their color stays what the legend says
        float most = max(color.r, max(color.g, color.b));
        color *= (1.0 - exp(-most)) / max(most, 1e-6);
    }
    outColor = vec4(color == vec3(0.0) ? color : shownAs(color, data, gl_FragCoord.xy), 1.0);
}

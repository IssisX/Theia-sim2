#version 460
// Signed-distance glyphs with a dark halo so labels stay legible over white-hot matter.
layout(set = 1, binding = 2) uniform sampler2D atlas;
layout(location = 0) in vec2 vUv;
layout(location = 1) flat in vec4 vColor;
layout(location = 2) flat in vec2 vHalo;
layout(location = 0) out vec4 outColor;
void main() {
    float d = (texture(atlas, vUv).r - 0.5) * vHalo.y;  // signed distance in display pixels
    float fill = clamp(d + 0.5, 0.0, 1.0) * vColor.a;
    float halo = smoothstep(-0.42 * vHalo.y, 0.0, d) * vHalo.x * vColor.a;
    float a = fill + halo * (1.0 - fill);
    if (a < 0.004) discard;
    outColor = vec4(vColor.rgb * fill, a);
}

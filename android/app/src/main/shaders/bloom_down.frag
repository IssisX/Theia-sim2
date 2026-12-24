#version 460
// 13-tap downsample; the first level also applies a soft knee so only hot matter blooms and
// empty space stays exactly black.
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant) uniform Push { vec2 texel; float knee; float first; } pc;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

vec3 fetch(vec2 o) {
    vec3 c = texture(src, vUv + o * pc.texel).rgb;
    if (pc.first < 0.5) return c;
    float l = max(c.r, max(c.g, c.b));
    c *= l * l / (l * l + pc.knee * pc.knee);
    return c / (1.0 + 0.35 * max(l - 4.0, 0.0));  // tame single-pixel fireflies
}

void main() {
    vec3 e = fetch(vec2(0.0));
    vec3 inner = fetch(vec2(-1, -1)) + fetch(vec2(1, -1)) + fetch(vec2(-1, 1)) + fetch(vec2(1, 1));
    vec3 cross4 = fetch(vec2(0, -2)) + fetch(vec2(-2, 0)) + fetch(vec2(2, 0)) + fetch(vec2(0, 2));
    vec3 corner = fetch(vec2(-2, -2)) + fetch(vec2(2, -2)) + fetch(vec2(-2, 2)) + fetch(vec2(2, 2));
    outColor = vec4(e * 0.125 + inner * 0.125 + cross4 * 0.0625 + corner * 0.03125, 1.0);
}

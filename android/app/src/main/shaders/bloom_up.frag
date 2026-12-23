#version 460
// Tent upsample, blended additively onto the next larger level.
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant) uniform Push { vec2 texel; float gain; float pad; } pc;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

void main() {
    vec2 t = pc.texel;
    vec3 c = texture(src, vUv).rgb * 4.0;
    c += (texture(src, vUv + vec2(-t.x, 0)).rgb + texture(src, vUv + vec2(t.x, 0)).rgb +
          texture(src, vUv + vec2(0, -t.y)).rgb + texture(src, vUv + vec2(0, t.y)).rgb) * 2.0;
    c += texture(src, vUv + vec2(-t.x, -t.y)).rgb + texture(src, vUv + vec2(t.x, -t.y)).rgb +
         texture(src, vUv + vec2(-t.x, t.y)).rgb + texture(src, vUv + vec2(t.x, t.y)).rgb;
    outColor = vec4(c / 16.0 * pc.gain, 1.0);
}

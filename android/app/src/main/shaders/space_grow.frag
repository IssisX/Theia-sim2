#version 460
// Brings the picture of a scene with stars to the size of the display, when the phone has no time to work out all of its
// dots: a cubic curve through those around (Catmull-Rom), which keeps edges and points of light crisp. The dots are read one
// by one. Left to the texture unit, mixing neighbors can round down each time, and that takes light out of the dark.
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant) uniform Push { vec2 texel; vec2 pad; } pc;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

void main() {
    ivec2 last = textureSize(src, 0) - 1;
    vec2 p = vUv / pc.texel - 0.5, dot_ = floor(p), f = p - dot_;
    vec2 a = f * (-0.5 + f * (1.0 - 0.5 * f)), b = 1.0 + f * f * (1.5 * f - 2.5), c = f * (0.5 + f * (2.0 - 1.5 * f)), d = f * f * (0.5 * f - 0.5);
    vec4 across = vec4(a.x, b.x, c.x, d.x), down = vec4(a.y, b.y, c.y, d.y);
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) sum += across[x] * down[y] * texelFetch(src, clamp(ivec2(dot_) + ivec2(x, y) - 1, ivec2(0), last), 0).rgb;
    outColor = vec4(max(sum, 0.0), 1.0);
}

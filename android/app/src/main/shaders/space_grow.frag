#version 460
// Brings the picture of a scene with stars to the size of the display, when the phone has no time to work out all of its
// dots: a cubic curve through those around (Catmull-Rom), which keeps edges and points of light crisp.
layout(set = 0, binding = 0) uniform sampler2D src;
layout(push_constant) uniform Push { vec2 texel; vec2 pad; } pc;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;

vec3 at(float x, float y) { return textureLod(src, vec2(x, y) * pc.texel, 0.0).rgb; }

void main() {
    vec2 p = vUv / pc.texel, dot_ = floor(p - 0.5) + 0.5, f = p - dot_;
    vec2 a = f * (-0.5 + f * (1.0 - 0.5 * f)), b = 1.0 + f * f * (1.5 * f - 2.5), c = f * (0.5 + f * (2.0 - 1.5 * f)), d = f * f * (0.5 * f - 0.5);
    // One look between two dots stands for both. The corners matter little.
    vec2 both = b + c, mid = dot_ + c / both, before = dot_ - 1.0, after = dot_ + 2.0;
    vec3 sum = at(mid.x, before.y) * (both.x * a.y) + at(before.x, mid.y) * (a.x * both.y) + at(mid.x, mid.y) * (both.x * both.y) +
               at(after.x, mid.y) * (d.x * both.y) + at(mid.x, after.y) * (both.x * d.y);
    outColor = vec4(max(sum / (both.x * (a.y + both.y + d.y) + both.y * (a.x + d.x)), 0.0), 1.0);
}

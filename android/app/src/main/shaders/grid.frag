#version 460
// Orbital-plane grid, -50 to +50 Earth radii: 1, 5 and 10 unit lines that fade before they alias.
#include "overlay_common.glsl"
layout(location = 0) in vec2 vPlane;
layout(location = 1) in float vDepth;
layout(location = 0) out vec4 outColor;

float lines(vec2 p, float spacing, float widthPx) {
    vec2 w = fwidth(p);
    vec2 d = abs(fract(p / spacing + 0.5) - 0.5) * spacing;
    vec2 a = 1.0 - smoothstep(vec2(widthPx * 0.5), vec2(widthPx * 0.5 + 1.0), d / max(w, 1e-6));
    vec2 fade = 1.0 - smoothstep(0.12, 0.45, w / spacing);
    a *= fade;
    return max(a.x, a.y);
}

void main() {
    float dp = fr.output_.z;
    float g = lines(vPlane, 1.0, 0.5 * dp) * 0.10;
    g = max(g, lines(vPlane, 5.0, 0.6 * dp) * 0.20);
    g = max(g, lines(vPlane, 10.0, 0.8 * dp) * 0.38);
    vec2 w = fwidth(vPlane);
    vec2 axis = 1.0 - smoothstep(vec2(0.5 * dp), vec2(0.5 * dp + 1.0), abs(vPlane) / max(w, 1e-6));
    g = max(g, max(axis.x, axis.y) * 0.75);
    vec2 border = 1.0 - smoothstep(vec2(0.6 * dp), vec2(0.6 * dp + 1.0), (50.0 - abs(vPlane)) / max(w, 1e-6));
    g = max(g, max(border.x, border.y) * 0.5);
    float a = g * fr.roche.w * visibility(vDepth);
    if (a < 0.002) discard;
    outColor = vec4(vec3(0.42, 0.55, 0.62) * a, a);
}

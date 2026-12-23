#version 460
// Antialiased segments of constant pixel width, clipped against the near plane.
#include "render_common.glsl"
layout(std430, set = 2, binding = 0) readonly buffer LineBlock { LineSegment seg[]; };
layout(location = 0) out vec4 vColor;
layout(location = 1) out vec4 vShape;   // across (px), half width (px), along (px), dash period (px)
layout(location = 2) out vec2 vDepth;   // view depth, occlusion strength

void main() {
    LineSegment s = seg[gl_VertexIndex / 6];
    const vec2 q[6] = vec2[](vec2(0, -1), vec2(1, -1), vec2(0, 1), vec2(0, 1), vec2(1, -1), vec2(1, 1));
    vec2 c = q[gl_VertexIndex % 6];
    vec2 size = fr.output_.xy;
    vec2 pa, pb;
    float za = 0.0, zb = 0.0;
    if (s.extra.x > 0.5) {
        pa = s.a.xy;
        pb = s.b.xy;
    } else {
        vec3 a = s.a.xyz, b = s.b.xyz;
        za = dot(a - fr.camPos.xyz, fr.camForward.xyz);
        zb = dot(b - fr.camPos.xyz, fr.camForward.xyz);
        float n = fr.range.x;
        if (za < n && zb < n) { gl_Position = vec4(2.0, 2.0, 0.0, 1.0); return; }
        if (za < n) { a = mix(a, b, (n - za) / (zb - za)); za = n; }
        if (zb < n) { b = mix(a, b, (n - za) / (zb - za)); zb = n; }
        vec4 ca = fr.viewProj * vec4(a, 1.0), cb = fr.viewProj * vec4(b, 1.0);
        pa = (ca.xy / ca.w * 0.5 + 0.5) * size;
        pb = (cb.xy / cb.w * 0.5 + 0.5) * size;
    }
    vec2 dir = pb - pa;
    float len = length(dir);
    dir = len > 1e-4 ? dir / len : vec2(1.0, 0.0);
    float half_ = s.a.w + 1.0;
    vec2 p = mix(pa, pb, c.x) + dir * (c.x * 2.0 - 1.0) * 0.5 + vec2(-dir.y, dir.x) * c.y * half_;
    vColor = mix(s.colorA, s.colorB, c.x);
    vShape = vec4(c.y * half_, s.a.w, c.x * len + s.extra.z, s.b.w);
    vDepth = vec2(mix(za, zb, c.x), s.extra.y);
    gl_Position = vec4(p / size * 2.0 - 1.0, 0.0, 1.0);
}

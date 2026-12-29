#version 460
// Antialiased segments with a width in pixels, clipped against the near plane. Where one goes on from
// the last, the two meet in the same corners: no pixel there is painted twice, and none is left out.
#include "render_common.glsl"
layout(std430, set = 2, binding = 0) readonly buffer LineBlock { LineSegment seg[]; };
layout(location = 0) out vec4 vColor;
layout(location = 1) out vec4 vShape;   // across (px), half width (px), along (px), dash period (px)
layout(location = 2) out vec3 vDepth;   // view depth, occlusion strength, how wide its dark edge is (px)

float depthOf(vec3 p) { return dot(p - fr.camPos.xyz, fr.camForward.xyz); }

// The point itself, or where the way from it to `to` passes the near plane.
vec3 inFront(vec3 p, vec3 to) {
    float z = depthOf(p), n = fr.range.x, ahead = depthOf(to) - z;
    return z < n && ahead > 0.0 ? mix(p, to, min((n - z) / ahead, 1.0)) : p;
}

vec2 pixel(vec3 p) {
    vec4 c = fr.viewProj * vec4(p, 1.0);
    return (c.xy / c.w * 0.5 + 0.5) * fr.output_.xy;
}

void main() {
    uint i = gl_VertexIndex / 6;
    LineSegment s = seg[i];
    const vec2 q[6] = vec2[](vec2(0, -1), vec2(1, -1), vec2(0, 1), vec2(0, 1), vec2(1, -1), vec2(1, 1));
    vec2 c = q[gl_VertexIndex % 6];
    bool end = c.x > 0.5, joined = (uint(s.extra.w) & (end ? 2u : 1u)) != 0u;

    // This corner's end of the segment, and the points before and after it on the way.
    vec3 here = end ? s.b.xyz : s.a.xyz, before = end ? s.a.xyz : here, after = end ? here : s.b.xyz;
    float halfWidth = s.a.w, z = 0.0;
    vec2 p, p0, p1;
    if (s.extra.x > 0.5) {
        p = here.xy;
        p0 = before.xy;
        p1 = after.xy;
    } else {
        vec3 other = end ? before : after;
        if (depthOf(here) < fr.range.x) {
            if (depthOf(other) < fr.range.x) { gl_Position = vec4(2.0, 2.0, 0.0, 1.0); return; }
            here = inFront(here, other);
            if (end) after = here; else before = here;
            joined = false;
        }
        if (joined && end) {
            after = seg[i + 1].b.xyz;
            halfWidth = seg[i + 1].a.w;
        } else if (joined) {
            before = seg[i - 1].a.xyz;
        }
        z = depthOf(here);
        p = pixel(here);
        p0 = pixel(inFront(before, here));
        p1 = pixel(inFront(after, here));
    }
    vec2 u = p - p0, v = p1 - p;
    float lu = length(u), lv = length(v);
    bool hasU = lu > 1e-3, hasV = lv > 1e-3;
    u = hasU ? u / lu : vec2(0.0);
    v = hasV ? v / lv : vec2(0.0);
    vec2 along = hasU || hasV ? u + v : vec2(1.0, 0.0);
    // Between two segments the corner lies on the line that halves their angle, on sharp turns not all the way out.
    vec2 across = vec2(-along.y, along.x) / (hasU && hasV ? max(1.0 + dot(u, v), 0.5) : 1.0);
    if (!joined) p += along * (end ? 0.5 : -0.5);
    // In front of a star a line needs a dark edge to be seen, as names have it.
    float edge = fr.space.x > 0.0 && s.extra.x < 1.5 ? 1.8 * fr.output_.z : 0.0, reach = c.y * (halfWidth + 1.0 + edge);
    p += across * reach;

    vColor = end ? s.colorB : s.colorA;
    vShape = vec4(reach, halfWidth, (end ? lu : 0.0) + s.extra.z, s.b.w);
    vDepth = vec3(z, s.extra.y, edge);
    gl_Position = vec4(p / fr.output_.xy * 2.0 - 1.0, 0.0, 1.0);
}

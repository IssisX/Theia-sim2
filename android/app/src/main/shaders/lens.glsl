// A black hole bends the light that passes it, so what is behind it is seen beside it. Needs render_common.glsl.
const float SHADOW = 2.598;  // horizons: light that would come from within this around a hole has fallen in

// By how much light turns that would have passed a hole at `away` horizons. Within one percent of the exact way.
float bending(float away) {
    float y = min(SHADOW / away, 0.9999);
    return -log(1.0 - y) - y * (0.2302 + y * (0.0637 + y * (0.0292 + 0.0771 * y)));
}

// Where something at `p` is seen: at the same distance from the eye, but in another direction. What is small and round there
// is drawn out: `drawn`, in the plane of the picture. `shade`: how far the light passes from the last hole that it went by,
// in shadows of that hole, right and up; and in `shadeOf` how that changes across the picture there.
vec3 seenAt(vec3 p, out mat2 drawn, out vec2 shade, out float shadeOf) {
    drawn = mat2(1.0);
    shade = vec2(1e4);
    shadeOf = 0.0;
    vec3 eye = fr.camPos.xyz;
    for (uint k = 0u; k < MAX_HOLES; ++k) {
        float horizon = fr.hole[k].w;
        if (horizon <= 0.0) continue;
        vec3 rel = p - eye, to = fr.hole[k].xyz - eye;
        float far = length(rel), along = dot(to, rel) / max(far, 1e-6), behind = far - along;
        if (along <= 0.0 || behind <= 0.0) continue;
        vec3 miss = rel * (along / far) - to;  // from the hole to where the straight way is nearest to it
        float b = length(miss), ring = 2.0 * horizon * along * behind / far;  // of a point exactly behind: that wide, squared
        vec3 way = b > 1e-5 * along ? miss / b : fr.camUp.xyz;
        float root = sqrt(b * b + 4.0 * ring), passes = 0.5 * (b + root);
        p = eye + normalize(to + way * passes) * far;
        vec2 m = vec2(dot(way, fr.camRight.xyz), dot(way, fr.camUp.xyz));
        m /= max(length(m), 1e-6);
        float wide = min(passes / max(b, 1e-6), 6.0), high = 0.5 + 0.5 * b / root;
        // high along m, wide across it
        mat2 one = mat2(wide + (high - wide) * m.x * m.x, (high - wide) * m.x * m.y, (high - wide) * m.x * m.y, wide + (high - wide) * m.y * m.y);
        drawn = one * drawn;
        float edge = SHADOW * horizon;
        if (passes / edge < length(shade)) {
            shade = m * (passes / edge);
            shadeOf = along / (far * edge);
        }
    }
    return p;
}

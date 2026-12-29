// A black hole bends the light that passes it, so what is behind it is seen beside it. Needs render_common.glsl.
const float SHADOW = 2.598;  // horizons: light that would come from within this around a hole has fallen in

// By how much light turns that would have passed a hole at `away` horizons. Within one percent of the exact way.
float bending(float away) {
    float y = min(SHADOW / away, 0.9999);
    return -log(1.0 - y) - y * (0.2302 + y * (0.0637 + y * (0.0292 + 0.0771 * y)));
}

// An eye that rests `here` horizons away from a hole sees light that has passed the hole nearer to it, as if from so much closer in.
float closer(float here) { return sqrt(1.0 - 1.0 / max(here, 1.0001)); }

// The angle whose half has the sine `x`, up to where a sine ends. From there on it goes on growing. All that is seen has less than 1.4.
float twice(float x) {
    x = min(x, 1.4);
    float y = x * x;
    return x * (2.0 + y * (0.33333 + y * (0.15 + y * 0.08929)));
}

// By how much light has turned when it gets to such an eye. `ahead` and `beside`: cosine and sine of the angle between the hole
// and where it is seen to come from. Light that has not been nearest to the hole yet has only turned by a little (the rule of
// Beloborodov, 2002). All other light is still going to turn by as much as light seen the other way around already has.
// Within 2 percent of the exact way from 2.5 horizons on.
float turned(float here, float ahead, float beside) {
    float c = closer(here), away = here / c, toward = abs(ahead), low = beside / sqrt(2.0 + 2.0 * toward), side = 1.0 - toward;
    side *= side;
    // Right beside the hole it is half of the full turn from both sides, or the sky has an edge there.
    float half_ = 0.5 * bending(max(away, SHADOW * 1.0002)) - twice(sqrt(0.5) / c) + twice(sqrt(0.5));
    float turn = twice(low / c) - twice(low) + half_ * side * side;
    return ahead > 0.0 ? bending(max(away * beside, SHADOW * 1.0002)) - turn : turn;
}

// How many horizons outside of the dark around the hole such light has passed. Behind the eye that goes on growing, to twice as far
// as beside it. An eye nearer than 1.5 horizons sees the sky only in a cone straight away from the hole. At the horizon that
// has closed, and from inside nothing is seen.
float outside(float here, float ahead, float beside) {
    float most = here / closer(here), away = most * (ahead < 0.0 ? 2.0 - beside : beside);
    return here > 1.5 ? away - SHADOW : here > 1.0 ? away - 2.0 * most + SHADOW : -SHADOW;
}

// The angle by which something seems to be further away from a hole than it is. Its light passes the hole at the distance `p`,
// `behind` after it set out and `along` before it is here. Either can be below 0: then it never comes nearest.
float shiftOf(float p, float along, float behind, float horizon) {
    float q = p * p, here = inversesqrt(along * along + q), there = inversesqrt(behind * behind + q);
    float a = along * here, b = behind * there;
    float both = a * b >= 0.0 ? (a + b) / q : (there * there - here * here) / (a - b);
    return horizon * p / (along + behind) * (there - here + behind * both);
}

// Where something at `p` is seen: at the same distance from the eye, but in another direction. What is small and round there
// is drawn out: `drawn`, in the plane of the picture. `shade`: how far the light passes from the last hole that it went by,
// in shadows of that hole, right and up; and in `shadeOf` how that changes across the picture there.
// CameraMatrices::seenAt() does the same for names and lines.
vec3 seenAt(vec3 p, out mat2 drawn, out vec2 shade, out float shadeOf) {
    drawn = mat2(1.0);
    shade = vec2(1e4);
    shadeOf = 0.0;
    vec3 eye = fr.camPos.xyz;
    for (uint k = 0u; k < MAX_HOLES; ++k) {
        float horizon = fr.hole[k].w;
        if (horizon <= 0.0) continue;
        vec3 rel = p - eye, to = fr.hole[k].xyz - eye;
        float far = max(length(rel), 1e-6), along = dot(to, rel) / far, behind = far - along;
        vec3 miss = rel * (along / far) - to;  // from the hole to where the straight way is nearest to it
        // Something right behind a hole is seen as a ring, that wide, squared.
        float b = max(length(miss), 1e-5 * far), ring = 2.0 * horizon * max(along, 0.0) * max(behind, 0.0) / far;
        vec3 way = length(miss) > 1e-5 * far ? miss / b : fr.camUp.xyz;
        float root = sqrt(b * b + 4.0 * ring), passes = 0.5 * (b + root), turn = shiftOf(passes, along, behind, horizon);
        float cosine = cos(turn), sine = sin(turn);
        p = eye + (rel * (cosine / far) + way * sine) * far;
        vec2 m = vec2(dot(way, fr.camRight.xyz), dot(way, fr.camUp.xyz));
        m /= max(length(m), 1e-6);
        float full = max((passes - b) / max(along, 1e-6), 1e-6);  // if both ends were far away
        float wide = clamp(cosine + along / b * sine, 0.2, 6.0), high = mix(1.0, 0.5 + 0.5 * b / root, clamp(turn / full, 0.0, 1.0));
        // high along m, wide across it
        mat2 one = mat2(wide + (high - wide) * m.x * m.x, (high - wide) * m.x * m.y, (high - wide) * m.x * m.y, wide + (high - wide) * m.y * m.y);
        drawn = one * drawn;
        float edge = SHADOW * horizon * closer(length(to) / horizon);
        if (along > 0.0 && behind > 0.0 && passes / edge < length(shade)) {
            shade = m * (passes / edge);
            shadeOf = along / (far * edge);
        }
    }
    return p;
}

// The way to where light set out that is seen to come from `look`, `far` from the eye: seenAt() the other way around.
vec3 wayTo(vec3 look, float far) {
    for (uint k = MAX_HOLES; k-- > 0u;) {
        if (fr.hole[k].w <= 0.0) continue;
        vec3 to = fr.hole[k].xyz - fr.camPos.xyz;
        float along = dot(to, look);
        vec3 miss = look * along - to;
        float p = max(length(miss), 1e-5 * far), turn = shiftOf(p, along, far - along, fr.hole[k].w);
        look = look * cos(turn) - miss * (sin(turn) / p);
    }
    return look;
}

float globeDepth(uint k) { return dot(fr.globe[k].xyz - fr.camPos.xyz, fr.camForward.xyz); }

// How light that is seen to come from `look` passes planet k beside stars: from its middle to where it is nearest, in radii of
// the planet. A black hole nearby draws planets out: all this is in a space where it is still round, and so is `way`.
vec3 rounded(uint k, vec3 v) { return v + fr.globeLong[k].xyz * (dot(fr.globeLong[k].xyz, v) * (1.0 / fr.globeLong[k].w - 1.0)); }
vec3 drawnOut(uint k, vec3 v) { return v + fr.globeLong[k].xyz * (dot(fr.globeLong[k].xyz, v) * (fr.globeLong[k].w - 1.0)); }
vec3 pastGlobe(uint k, vec3 look, out vec3 way) {
    vec3 to = fr.globe[k].xyz - fr.camPos.xyz;
    way = normalize(rounded(k, wayTo(look, length(to))));
    to = rounded(k, to);
    return (way * dot(to, way) - to) / fr.globe[k].w;
}

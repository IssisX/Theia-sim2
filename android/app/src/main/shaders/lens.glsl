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

// Cosine less one and sine of an angle. Those of a GPU may be off by 1/2048, and then light that turns by little seems to come from
// a dot and a half further on. These are right to the last digits there, and to 0.00005 for any angle.
vec2 turning(float angle) {
    float x = 0.5 * angle - 3.14159265 * round(0.15915494 * angle), y = x * x;
    float s = x * (1.0 - y * (1.6666667e-1 - y * (8.3333333e-3 - y * (1.9841270e-4 - y * 2.7557319e-6))));
    float c = 1.0 - y * (0.5 - y * (4.1666667e-2 - y * (1.3888889e-3 - y * 2.4801587e-5)));
    return vec2(-2.0 * s * s, 2.0 * s * c);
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

// Where light goes on its way past a hole, for all that is found along the eye's straight way: other holes and planets. That way
// passes the hole `by` away, after `past` (below 0: behind the eye). Where it has come `reach` far, light is nearer to the hole by
// x times `by`, and it goes toward it by y times `by` for each step ahead. That is a hyperbola which begins by Newton's law and
// ends having turned as much as light really does. Places are those of the calculation, where the horizon is one horizon from the
// middle. Within 0.03 horizons of the exact way on average, for eyes from 3 to 50 horizons away, and 0.3 right beside the dark.
// Only near the eye the way is taken as straight: lengths toward the hole are longer there than sideways, and what the camera
// follows would not stay in the middle of the picture.
vec2 pulled(float by, float past, float size, float reach) {
    float away = length(vec2(past, by)), turn = 0.5 * min(turned(away / size, past / away, by / away), 1.2), y = turn * turn;
    float bow = turn * (15.0 - y) / (15.0 - 6.0 * y), full = 2.0 * bow / (1.0 - bow * bow);  // tangents of half the turn and of all of it
    float mid = past + by * bow;  // its two straight ends meet a bit behind the hole
    float far = length(vec2(mid, by)), here = mid / far, root = length(vec2(reach - mid, by)), there = (reach - mid) / root;
    // Right beside the eye the two nearly cancel. This way no digits get lost.
    float both = here * there >= 0.0 ? here + there : by * by * reach * (2.0 * mid - reach) / (root * root * far * far * (here - there));
    float more = mix(size, by * full / max(1.0 + here, 1e-3), 0.5 + 0.5 * there) / (by * by) * both;
    float places = 0.5 * size * (1.0 / away - 1.0 / length(vec2(reach - past, by))) * smoothstep(0.0, 1.0, reach / away);
    return vec2(more * reach * root / (root + far) + places, more);
}

// Where something at `p` is seen: at the same distance from the eye, but in another direction. What is small and round there
// is drawn out: `drawn`, in the plane of the picture. `shade`: how far the light passes from the last hole that it went by,
// in shadows of that hole, right and up; and in `shadeOf` how that changes across the picture there.
// This is pulled() the other way around, in one step: within 0.03 horizons of the exact way on average and 0.15 everywhere, for
// eyes from 2.5 horizons away on. CameraMatrices::seenAt() does the same for names and lines.
vec3 seenAt(vec3 p, out mat2 drawn, out vec2 shade, out float shadeOf) {
    drawn = mat2(1.0);
    shade = vec2(1e4);
    shadeOf = 0.0;
    vec3 eye = fr.camPos.xyz, rel = p - eye;
    float far = max(length(rel), 1e-6);
    rel /= far;
    vec3 seen = rel;
    for (uint k = 0u; k < MAX_HOLES; ++k) {
        float size = fr.hole[k].w;
        if (size <= 0.0) continue;
        vec3 to = fr.hole[k].xyz - eye, way = rel * dot(to, rel) - to;  // from the hole to where the straight way is nearest to it
        float along = dot(to, rel), last = far - along, front = max(along, 0.0), b = length(way), dist = max(length(to), 1e-3 * size);
        way = b > 1e-5 * far ? way / b : fr.camUp.xyz;
        b = max(b, 1e-5 * far);
        // By Newton's law light from there turns by size / dist * tan(half the angle at the hole between there and the eye). Here
        // that is times b, and for places as the calculation has them, see pulled().
        float away = length(vec2(last, b));
        vec3 between = (p - fr.hole[k].xyz) / away + to / dist;
        float pull = size / far * max(0.5 * away * dot(between, between) + 0.5 * b * b * (1.0 / dist - 1.0 / away) * smoothstep(0.0, 1.0, far / dist), 0.0);
        // The farther it turns the farther out it passes, so something right behind a hole is seen as a ring. Close by it turns by more.
        float passes = 0.5 * (b + sqrt(b * b + 4.0 * front * pull)), over = min(size / passes, 1e3);
        float turn = pull / passes * (1.0 + 0.2125 * over * (1.0 + along / dist) * (1.0 + last / away));
        vec2 arc = turning(turn);
        seen += rel * arc.x + way * arc.y;
        float high = clamp(1.0 / (1.0 + front * pull / (passes * passes) * (1.0 + over * (2.0 + 9.0 * over * over))), 0.3, 1.0);
        passes = b + b * arc.x + along * arc.y;
        float wide = clamp(passes / b, 0.2, 6.0);
        // high along m, wide across it
        vec2 m = vec2(dot(way, fr.camRight.xyz), dot(way, fr.camUp.xyz));
        m /= max(length(m), 1e-6);
        mat2 one = mat2(wide + (high - wide) * m.x * m.x, (high - wide) * m.x * m.y, (high - wide) * m.x * m.y, wide + (high - wide) * m.y * m.y);
        drawn = one * drawn;
        float edge = SHADOW * size * closer(dist / size);
        if (along > 0.0 && last > 0.0 && passes / edge < length(shade)) {
            shade = m * (passes / edge);
            shadeOf = along / (far * edge);
        }
    }
    return eye + normalize(seen) * far;
}

float globeDepth(uint k) { return dot(fr.globe[k].xyz - fr.camPos.xyz, fr.camForward.xyz); }

// How light that is seen to come from `look` passes planet k beside stars: from its middle to where it is nearest, in radii of
// the planet, and `way`, where it goes there. A black hole nearby draws planets out: all this is in a space where it is still round.
vec3 rounded(uint k, vec3 v) { return v + fr.globeLong[k].xyz * (dot(fr.globeLong[k].xyz, v) * (1.0 / fr.globeLong[k].w - 1.0)); }
vec3 drawnOut(uint k, vec3 v) { return v + fr.globeLong[k].xyz * (dot(fr.globeLong[k].xyz, v) * (fr.globeLong[k].w - 1.0)); }
vec3 pastGlobe(uint k, vec3 look, out vec3 way) {
    vec3 to = fr.globe[k].xyz - fr.camPos.xyz;
    float reach = dot(to, look);
    way = look;
    to -= look * reach;
    for (uint i = 0u; i < MAX_HOLES && fr.hole[i].w > 0.0; ++i) {
        vec3 hole = fr.hole[i].xyz - fr.camPos.xyz;
        float past = dot(hole, look);
        hole -= look * past;
        vec2 pull = pulled(max(length(hole), 1e-2 * fr.hole[i].w), past, fr.hole[i].w, reach);
        to -= hole * pull.x;
        way += hole * pull.y;
    }
    way = normalize(rounded(k, way));
    to = rounded(k, to);
    return (way * dot(to, way) - to) / fr.globe[k].w;
}

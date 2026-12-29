// How light that the eye sees goes past the black holes of a scene, the nearest first. HOLES: with more than one, each has a say in
// where it goes past the others. Needs lens.glsl.
struct Light {
    vec3 look;       // the way it seems to come
    vec3 from, way;  // behind the holes so far: where it would have come by, had it gone straight `way`
    float turned_;   // the most that one hole has turned it
};
struct Passing {
    vec3 to;     // where the hole is, from where the light comes by
    vec3 aim;    // the way it goes there
    vec3 miss;   // from where it is nearest to the hole over to that
    float along, near;  // how far ahead that is, and how far from the hole
    float here, ahead, beside;  // how far away the hole is in horizons, cosine and sine of the angle that it is seen at
};
Light lightFrom(vec3 look) { return Light(look, fr.camPos.xyz, look, 0.0); }

Passing passing(uint k, Light l) {
    Passing p;
    p.to = fr.hole[k].xyz - l.from;
    p.aim = l.way;
#if HOLES > 1
    if (fr.hole[1].w > 0.0) {
        // Light does not turn at one point of its way past a hole, but along a hyperbola. So beside this hole it has taken only a
        // part of its turn by another one, be that behind this one or in front. What another one has turned far comes from there.
        vec3 straight = fr.hole[k].xyz - fr.camPos.xyz, off = vec3(0.0), then = l.look;
        float reach = dot(straight, l.look), wideOf = length(straight - l.look * reach), horizon = fr.hole[k].w;
        for (uint i = 0u; i < MAX_HOLES && fr.hole[i].w > 0.0; ++i) {
            if (i == k) continue;
            vec3 other = fr.hole[i].xyz - fr.camPos.xyz;
            float past = dot(other, l.look), gone = max(length(vec2(reach - past, wideOf)), horizon);
            other -= l.look * past + (straight - l.look * reach) * horizon * (1.0 / (gone + abs(reach - past)) - 0.5 / gone);  // this hole has pulled at it too
            vec2 pull = pulled(max(length(other), 1e-2 * fr.hole[i].w), past, fr.hole[i].w, reach);
            off += other * pull.x;
            then += other * pull.y;
        }
        then = normalize(then);
        float sharp = smoothstep(0.7, 1.2, l.turned_);
        p.to = mix(straight + (then - l.look) * reach - off, p.to, sharp);
        p.aim = normalize(mix(then, l.way, sharp));
    }
#endif
    p.along = dot(p.to, p.aim);
    float far = max(length(p.to), 1e-9);
    p.miss = p.to - p.aim * p.along;
    p.near = length(p.miss);
    p.here = far / fr.hole[k].w;
    p.ahead = p.along / far;
    p.beside = p.near / far;
    return p;
}

// On behind the hole.
void goOn(uint k, Passing p, inout Light l) {
    vec3 miss = p.miss / max(p.near, 1e-9);
    float turn = turned(p.here, p.ahead, p.beside), on = dot(l.way, p.aim), by = dot(l.way, miss);
    vec2 arc = turning(turn);
    float reach = dot(fr.hole[k].xyz - l.from, l.way);
    vec3 nearest = l.from + l.way * reach;
    l.way = normalize(l.way + p.aim * (on * arc.x - by * arc.y) + miss * (by * arc.x + on * arc.y));
    // Light that has turned far goes on from there. Had it come straight, what lies on that side of the hole would be seen beside it too.
    l.from = nearest - l.way * (reach > 0.0 ? reach * (1.0 - smoothstep(0.8, 1.4, turn)) : reach);
    l.turned_ = max(l.turned_, turn);
}

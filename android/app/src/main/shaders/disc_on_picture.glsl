// Where the discs of stars end on the picture. Needs particle.glsl and fit.glsl.

// A place from the middle of the picture, as viewRay() has it, for the way there from the eye.
vec2 placeSeen(vec3 to) {
    return vec2(dot(to, fr.camRight.xyz) / fr.camRight.w, -dot(to, fr.camUp.xyz)) * (fr.camPos.w / dot(to, fr.camForward.xyz));
}
// What insideDisc() counts in, in radii of the star.
float insideDot(uint o) { return fit[o + 7u].w * dotAt(1.0) / 3.6; }
// How far such a place is inside of the disc of a star, in 0.14 dots of the picture. Below 0 it is beside that. x: of the whole disc,
// y: of a star that is cut open only the half that is left has one.
vec2 insideDisc(uint o, vec2 at) {
    vec4 eye = fit[o + 7u], ahead = fit[o + 8u] + fit[o + 9u] * at.x + fit[o + 10u] * at.y;
    float rim = fit[o + 11u].x;
    Past p = pastStar(eye.xyz, ahead.xyz, outlineAt(o, at));
    vec2 away = vec2(p.b * p.b);
    if (cutOpen()) {
        float top = aboveCut(fr.camPos.xyz), fall = -ahead.w / p.far;
        if (top > fall * p.along) {  // it meets the plane of the cut only where it leaves the star again
            vec3 met = eye.xyz + p.ray * (top / (fall + (fall < 0.0 ? -1e-9 : 1e-9)));
            float far = max(length(met), 1e-6), one = far / reachOf(o, met / far);
            away.y = max(away.y, one * one);
        }
    }
    bool within = dot(eye.xyz, eye.xyz) < rim * rim;  // for an eye in there it is all around
    return p.along > 0.0 || within ? (rim - away / rim) / insideDot(o) : vec2(-1e3);
}

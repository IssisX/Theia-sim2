// How far beside the middle of a star's disc one looks, squared, in radii of that. For `ray` and `far` see gas.glsl. Of a star that is
// cut open there is nothing either of the half that is taken away: where the way through it lies above the plane of the cut and meets
// that beyond the rim.
vec2 besideDisc(vec4 ray, float far) {
    float aside = dot(ray.xy, ray.xy), all_ = aside + ray.z * ray.z, away = far * aside / all_;
    if (!cutOpen()) return vec2(away);
    float top = aboveCut(fr.camPos.xyz), fall = top - ray.w, to = top / (fall + (fall < 0.0 ? -1e-9 : 1e-9));
    return vec2(away, top * all_ > ray.z * fall ? max(away, far * (1.0 - 2.0 * to * ray.z + to * to * all_)) : away);
}

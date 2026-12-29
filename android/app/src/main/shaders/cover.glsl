// How much of the picture a thing may cover. Boxes are left, bottom, right and top as fromMiddle() has them. Needs render_common.glsl.
const vec4 NOWHERE = vec4(1.0, 1.0, -1.0, -1.0), EVERYWHERE = vec4(-1e3, -1e3, 1e3, 1e3);
bool isNowhere(vec4 box) { return box.x > box.z; }
vec4 bothOf(vec4 a, vec4 b) { return isNowhere(a) ? b : isNowhere(b) ? a : vec4(min(a.xy, b.xy), max(a.zw, b.zw)); }

// What a ball covers that a camera sees at `to`: right, down and ahead of it. `rows`: that space has been made of one where it was
// round and `r` large, by which matrix.
vec4 silhouette(vec3 to, mat3 rows, float r) {
    vec3 own = vec3(dot(rows[0], rows[0]), dot(rows[1], rows[1]), dot(rows[2], rows[2])) * (r * r) - to * to;
    if (own.z >= -1e-3 * to.z * to.z) return own.z > 0.0 || to.z > 0.0 ? EVERYWHERE : NOWHERE;
    if (to.z <= 0.0) return NOWHERE;
    vec2 both = vec2(dot(rows[0], rows[2]), dot(rows[1], rows[2])) * (r * r) - to.xy * to.z;
    vec2 mid = both / own.z, wide = sqrt(max(both * both - own.xy * own.z, 0.0)) / abs(own.z);
    return vec4(mid - wide, mid + wide);
}
// What a ball `to` from the eye covers.
vec4 boxOf(vec3 to, float r) {
    vec3 one = vec3(fr.camPos.w / fr.camRight.w, fr.camPos.w, 1.0);
    vec3 at = vec3(dot(to, fr.camRight.xyz), -dot(to, fr.camUp.xyz), dot(to, fr.camForward.xyz));
    return dot(at, at) <= r * r * 1.0001 ? EVERYWHERE : silhouette(at * one, mat3(one.x, 0.0, 0.0, 0.0, one.y, 0.0, 0.0, 0.0, 1.0), r);
}

// Corner `k` of 6 of that much of the picture, and two dots more on every side.
vec4 cornerOf(vec4 box, int k, vec2 texel) {
    if (isNowhere(box)) return vec4(2.0, 2.0, 0.0, 1.0);
    vec2 middle = vec2(fr.camUp.w, fr.camForward.w);
    box = clamp(box + middle.xyxy + vec4(-4.0, -4.0, 4.0, 4.0) * texel.xyxy, -1.0, 1.0);
    return vec4((0x32 >> k & 1) != 0 ? box.z : box.x, (0x2C >> k & 1) != 0 ? box.w : box.y, 0.0, 1.0);
}

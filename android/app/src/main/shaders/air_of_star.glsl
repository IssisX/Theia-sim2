// How far the air of a star reaches, and how much of the picture that and its arcs cover. Needs fit.glsl and cover.glsl.
const float AIR_REACH = 6.0;       // radii
const float POINT_REACH = 200.0;   // dp around a star that is a bright point from afar
const float POINT_DISC = 40.0, SMALL_DISC = 8.0;  // dp: how large its disc is when that ends, and when it no longer lies over the disc

// What of the picture looks past `at`, a place in the space where a star is round, at less than `r` of its radii.
vec4 boxNear(uint o, vec3 at, float r) {
    mat3 back = inverse(mat3(fit[o + 9u].xyz, fit[o + 10u].xyz, fit[o + 8u].xyz));
    vec3 to = at - fit[o + 7u].xyz;
    return dot(to, to) <= r * r * 1.0001 ? EVERYWHERE : silhouette(back * to, transpose(back), r);
}

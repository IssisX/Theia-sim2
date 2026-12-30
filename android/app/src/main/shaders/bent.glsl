// A black hole near by does not only draw a star out into an egg, it bends it as well. How far the star reaches some `way` (length 1,
// turned its own way), as a share of what it would if it was an egg: all smooth terms up to the fourth degree. For `by` see star_fit.comp.
float bentBy(vec4 by[8], vec3 way) {
    vec3 two = way * way, mixed = way * way.yzx;
    vec3 even = vec3(dot(two, by[2].xyz), dot(two, by[3].xyz), dot(two, by[4].xyz)), odd = vec3(dot(two, by[5].xyz), dot(two, by[6].xyz), dot(two, by[7].xyz));
    return 1.0 + dot(two * two, by[0].xyz) + dot(two * two.yzx, by[1].xyz) + dot(mixed, even) + dot(way, odd) + by[7].w * mixed.x * way.z;
}
// How far matter that was at `first` still lies where it belongs in a star, and not farther out. `now`: where it would be if that was round.
float inPlace(vec3 now, vec3 first, float bent) {
    return (1.0 - smoothstep(0.28, 0.50, length(now - first))) * (1.0 - smoothstep(0.03 + 0.07 * bent, 0.12 + 0.13 * bent, length(now) - length(first)));
}
// Around the middle of a star on the picture this goes from 0 to OUTLINE, a little unevenly. `way`: from there, see outlineAt() in fit.glsl.
float turnOf(vec2 way) {
    float up = way.y / max(abs(way.x) + abs(way.y), 1e-30);
    return clamp(0.25 * float(OUTLINE) * (1.0 + (way.x < 0.0 ? 2.0 - up : up)), 0.0, float(OUTLINE) - 1e-3);
}

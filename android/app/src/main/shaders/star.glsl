// The surface of a star. It is worked out for the place that matter had when its star was whole, so grain and spots go where
// the matter goes: they turn with it, are drawn out with it, and blur where matter from all over is mixed. Needs space.glsl.
const float GRAIN_MEAN = 0.45;  // of the pattern of boiling cells

// Cells of gas rise, spread and sink again within a quarter of an hour. Before a pattern is old the next one takes over: `now` and
// `next` say where each of the two is taken from and how much it counts, see space_gas.frag.
float boiling(vec3 p, float lod, float often, vec4 now, vec4 next) {
    lod += log2(often * float(SPACE_GRAIN));
    return now.w * (textureLod(grainTex, p * often + now.xyz, lod).r - GRAIN_MEAN) + next.w * (textureLod(grainTex, p * often + next.xyz, lod).r - GRAIN_MEAN);
}

// Swirls and threads of gas that is stirred up. However far it has been drawn out, they are about as large in the picture,
// and more of them show up from nearby. Means are taken off. `lod`: see grain(). `even`: how even it is drawn out there. Where that
// is far and one way only, all that would be left of them are hairs. `many`: how many there are in one length of a star.
vec4 swirlsAt(vec3 home, float lod, float even, float many) {
    float level = log2(clamp(many, 0.25, 32.0)), low = floor(level), next = level - low, often = exp2(low);
    lod += low + log2(float(SPACE_GRAIN));
    vec4 a = textureLod(grainTex, (home + 0.37 * low) * often, lod), b = textureLod(grainTex, (home + 0.37 * (low + 1.0)) * (2.0 * often), lod + 1.0);
    return (mix(a, b, next) - vec4(GRAIN_MEAN, 0.42, 0.5, 0.5)) * (mix(0.25, 1.0, smoothstep(0.05, 0.45, even)) * inversesqrt(next * next + (1.0 - next) * (1.0 - next)));
}

// How much brighter or darker than the rest the inside of a star is that is cut open: its core flickers, light seeps out through
// the calm layers around it, and the outer third boils.
float insideAt(vec3 home, float lod, vec4 now, vec4 next) {
    float far = max(length(home), 0.05), core = 1.0 - smoothstep(0.16, 0.30, far), boils = smoothstep(0.62, 0.78, far);
    float seeps = grain(home / far, lod - log2(far), 1.3).b + grain(home, lod, 1.1).b - 1.0;
    return max(1.0 + 0.35 * core * boiling(home, lod, 7.0, now, next) + 0.45 * (1.0 - core) * (1.0 - boils) * seeps +
               boils * (0.75 * boiling(home, lod, 2.3, now, next) + 0.35 * boiling(home.yzx, lod, 6.1, now, next)), 0.03);
}
// The same of its surface, 1 on average: cells and spots.
float surfaceAt(vec3 home, float lod, vec4 now, vec4 next) {
    float far = length(home);
    vec3 out_ = home / max(far, 1e-4);
    float outside = smoothstep(0.30, 0.62, far);  // what was deep inside has neither cells nor spots
    vec4 wide = grain(home, lod, 0.55);
    float bright = 1.0 + 0.85 * (wide.b - 0.5) + 0.55 * (wide.g - 0.35) +
                   (0.50 * boiling(home, lod, 3.6, now, next) + 0.55 * boiling(home.yzx, lod, 9.7, now, next)) * mix(0.55, 1.0, outside);
    float size = exp2(lod), marked = outside * (1.0 - smoothstep(0.03, 0.12, size));  // spots smaller than a dot do not make it black
    if (marked <= 0.0) return max(bright, 0.03);
    // First which spots are near, then only those.
    uint near = 0u;
    for (int k = 0; k < STAR_SPOTS; ++k) near |= dot(out_, fr.spot[k].xyz) > 1.0 - 8.0 * fr.spot[k].w * fr.spot[k].w ? 1u << k : 0u;
    while (near != 0u) {
        int k = findLSB(near);
        near &= near - 1u;
        vec4 spot = fr.spot[k];
        vec3 to = out_ - spot.xyz;
        float wide_ = length(to), away = wide_ / spot.w;
        vec3 way = to / max(wide_, 1e-5);
        float edge = away + 0.50 * (grain(home, lod, 3.1).b - 0.5) + 0.12 * (grain(home, lod, 9.0).a - 0.5);
        float streaks = grain(way + 0.11 * float(k), lod - log2(spot.w), 1.3).a;  // from the middle out
        float dark = mix(0.08, 0.22 + 0.75 * streaks, smoothstep(0.40, 0.50, edge + 0.3 * (streaks - 0.5)));
        float around = grain(home, lod, 2.3).g * exp(-0.22 * edge * edge);  // the net of fields that holds a spot shines
        bright = mix(bright * (1.0 + 1.5 * around * marked), dark, (1.0 - smoothstep(0.84, 1.04, edge + 0.4 * (streaks - 0.5))) * marked);
    }
    return max(bright, 0.03);
}
// And of gas that is stirred up, where neither cells nor spots last.
float stirredAt(vec3 home, float lod, vec4 swirls) {
    vec4 wide = grain(home, lod, 0.55);
    return max(1.0 + 1.1 * swirls.b + 0.9 * swirls.g + 0.85 * (wide.b - 0.5) + 0.55 * (wide.g - 0.35), 0.03);
}
// Thin gas: threads that are drawn out with it. `share`: how opaque it is, which they change as well.
float strandsAt(vec4 swirls, float calm, inout float share) {
    // Where next to nothing is there, single particles would show.
    float net = (0.45 * swirls.g + 0.90 * swirls.b) * smoothstep(0.03, 0.30, share) * (1.0 - 0.8 * calm);
    share = clamp(share * (1.0 + 2.0 * net * (1.0 - share)), 0.0, 1.0);
    return max(1.0 + 1.7 * net, 0.05);
}
// Darker is cooler, and so redder. `hot`: 0 like the Sun, 1 so hot that it stays almost white.
vec3 tinted(float bright, float hot) { return exp2(log2(bright) * mix(vec3(0.75, 1.20, 1.85), vec3(0.45, 1.00, 1.50), hot)); }

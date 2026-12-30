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
// Which way the gas near the surface lies: along the field that reaches from the spots of one pole to those of the other. `out_`: where, 1 away
// from the middle. How strong it is there comes with it.
vec3 fieldAt(vec3 out_, float lod) {
    const uint SOUTH = 0x2A96u;  // which spots are of the other pole
    vec3 along = 0.22 * (vec3(grain(out_, lod, 0.33).b, grain(out_.zxy, lod, 0.33).b, grain(out_.yzx, lod, 0.33).b) - 0.5);
    for (int k = 0; k < STAR_SPOTS; ++k) {
        vec4 spot = fr.spot[k];
        vec3 to = spot.xyz - out_;
        along += to * ((SOUTH >> k & 1u) != 0u ? -spot.w : spot.w) / (dot(to, to) + 0.2 * spot.w * spot.w);
    }
    return along - out_ * dot(along, out_);
}
// Threads of gas that lie along `way`: 0 on average. `often`: how fine, `reach`: how long, in radii. While a pattern lasts it flows along them.
float threadsAt(vec3 home, vec3 way, float often, float reach, float lod, vec4 now, vec4 next, vec2 flows) {
    const int TAPS = 10;
    float sum = 0.0;
    for (int k = 0; k < 2; ++k) {
        vec4 set = k == 0 ? now : next;
        vec3 at = (home + way * (0.8 * reach * flows[k])) * often + set.xyz, step_ = way * (reach * often / float(TAPS));
        float one = 0.0;
        for (int i = 0; i < TAPS; ++i) one += (1.0 - 0.065 * abs(float(2 * i - TAPS + 1))) * (textureLod(grainTex, at + step_ * (float(i) - 0.5 * float(TAPS - 1)), lod).a - 0.5);
        sum += set.w * one;
    }
    return 0.42 * sum;
}
// The same of its surface, 1 on average: cells, threads and spots.
float surfaceAt(vec3 home, float lod, vec4 now, vec4 next, vec2 flows) {
    float far = length(home), size = exp2(lod);
    vec3 out_ = home / max(far, 1e-4);
    float outside = smoothstep(0.30, 0.62, far);  // what was deep inside has neither cells nor spots
    vec4 wide = grain(home, lod, 0.55), mid = grain(home, lod, 1.9);
    vec3 way = fieldAt(out_, lod);
    float strong = length(way), drawn = smoothstep(0.0, 0.10, strong), less = mix(0.45, 1.0, drawn);  // where there is no field they are lumps
    way *= drawn / max(strong, 1e-4);
    // As fine as the picture can show, and coarser ones that stay as they are from wherever one looks.
    float level = -log2(size * 1.25 * float(SPACE_GRAIN)), low = floor(level), over = smoothstep(0.6, 1.0, level - low);
    float fine = threadsAt(home, way, exp2(low), 26.0 * size, 0.6, now, next, flows);
    if (over > 0.0) fine = mix(fine, threadsAt(home, way, exp2(low + 1.0), 26.0 * size, 0.6, now, next, flows), over) * inversesqrt(over * over + (1.0 - over) * (1.0 - over));
    fine *= less;
    float coarse = less * threadsAt(home + 0.37, way, 1.7, max(0.13, 24.0 * size), max(lod + log2(1.7 * float(SPACE_GRAIN)), 0.0), now, next, flows);
    float cells = 0.30 * boiling(home, lod, 3.6, now, next) + 0.30 * boiling(home.yzx, lod, 9.7, now, next);
    float bright = 0.62 * (1.0 + 0.70 * (wide.b - 0.5) + 0.50 * (wide.g - 0.35) + (1.1 * (mid.g - 0.35) + cells) * outside);
    bright *= exp((3.2 * fine + 4.0 * coarse) * outside);
    bright *= 1.0 - 0.72 * outside * curtainAt(out_, lod) * smoothstep(-0.25, 0.10, 0.15 - fine - coarse);
    float marked = outside * (1.0 - smoothstep(0.03, 0.12, size));  // spots smaller than a dot do not make it black
    if (marked <= 0.0) return max(bright, 0.03);
    // First which spots are near, then only those.
    uint near = 0u;
    for (int k = 0; k < STAR_SPOTS; ++k) near |= dot(out_, fr.spot[k].xyz) > 1.0 - 30.0 * fr.spot[k].w * fr.spot[k].w ? 1u << k : 0u;
    float warp = 1.1 * (grain(home, lod, 2.3).b - 0.5) + 0.8 * (grain(home, lod, 5.1).b - 0.5) + 0.5 * (grain(home, lod, 11.0).b - 0.5);
    float plage = 0.0, umbra = 0.0, penumbra = 0.0;
    while (near != 0u) {
        int k = findLSB(near);
        near &= near - 1u;
        vec4 spot = fr.spot[k];
        float away = length(out_ - spot.xyz) / spot.w, edge = away + warp;
        umbra = max(umbra, 1.0 - smoothstep(0.38, 0.60, edge + 0.5 * fine));
        penumbra = max(penumbra, 1.0 - smoothstep(0.86, 1.14, edge + 0.9 * fine));
        plage = max(plage, exp(-0.09 * away * away));
    }
    bright *= 1.0 + marked * plage * (0.2 + 1.2 * smoothstep(0.35, 0.62, mid.g + 0.4 * (wide.b - 0.5)));
    bright = mix(bright, 0.26 * exp(5.0 * fine), penumbra * marked);
    bright = mix(bright, 0.035 + 0.10 * max(fine, 0.0), umbra * marked);
    return max(bright, 0.03);
}
// And of gas that is stirred up, where neither cells nor spots last: threads on threads, down to those that the picture just shows.
float stirredAt(vec3 home, float lod, vec4 swirls) {
    vec4 wide = grain(home, lod, 0.55);
    return max(0.80 * exp(1.5 * swirls.b + 1.4 * swirls.g + 2.6 * swirls.a + 0.6 * (wide.b - 0.5) + 0.4 * (wide.g - 0.35)), 0.03);
}
// Thin gas: threads that are drawn out with it. `share`: how opaque it is, which they change as well.
float strandsAt(vec4 swirls, float calm, inout float share) {
    // Where next to nothing is there, single particles would show.
    float net = (0.45 * swirls.g + 0.90 * swirls.b) * smoothstep(0.03, 0.30, share) * (1.0 - 0.8 * calm);
    share = clamp(share * (1.0 + 2.0 * net * (1.0 - share)), 0.0, 1.0);
    return max(1.0 + 1.7 * net, 0.05);
}
// Darker is cooler, and so redder. `hot`: see hotness(). Gas that hot is blue all over, which one sees best where it dazzles less. `calm`: 0 where it is stirred up:
// its threads end in flames.
vec3 tinted(float bright, float hot, float calm) {
    return exp2(log2(bright) * mix(vec3(0.75, 1.20, 1.85), mix(vec3(0.35, 0.85, 1.55), vec3(1.30, 0.95, 0.68), calm), hot));
}

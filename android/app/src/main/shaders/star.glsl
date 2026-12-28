// The surface of a star. It is worked out for the place that matter had when its star was whole, so grain and spots go where
// the matter goes: they turn with it, are drawn out with it, and blur where matter from all over is mixed. Needs
// render_common.glsl, and grainTex from space_grain.comp.
const float GRAIN_MEAN = 0.45;  // of the pattern of boiling cells
const float RIM = 0.86;         // radii of a star from where it lets light through

// Spots, mostly in pairs, on either side of the equator: the way to the middle, and how wide, in radii of the star.
const int SPOTS = 14;
const vec4 SPOT[SPOTS] = vec4[SPOTS](
    vec4(-0.9118, -0.3319, 0.2419, 0.070), vec4(-0.8325, -0.5202, 0.1908, 0.042), vec4(-0.8595, -0.4192, 0.2924, 0.020),
    vec4(-0.3253, -0.8937, -0.3090, 0.085), vec4(-0.1177, -0.9587, -0.2588, 0.048), vec4(-0.2100, -0.9097, -0.3584, 0.024),
    vec4(0.4636, -0.8030, 0.3746, 0.050), vec4(0.5950, -0.7348, 0.3256, 0.034), vec4(0.9192, 0.3345, 0.2079, 0.080),
    vec4(0.8283, 0.5379, 0.1564, 0.055), vec4(0.2532, 0.9448, -0.2079, 0.058), vec4(0.1029, 0.9794, -0.1736, 0.030),
    vec4(-0.6040, 0.7198, 0.3420, 0.066), vec4(-0.7637, 0.5755, 0.2924, 0.042));

// How far a star that is still whole reaches over the dot of the picture that `ray` goes through, 0 to 1.
float calmAt(vec3 ray) {
    float calm = 0.0;
    for (uint k = 0u; k < uint(fr.space.z); ++k) {
        vec3 to = fr.star[k].xyz - fr.camPos.xyz;
        float away = length(to - ray * dot(to, ray)) / fr.star[k].w;
        calm = max(calm, fr.starLook[k].x * (1.0 - smoothstep(1.2, 1.6, away)));
    }
    return calm;
}

// `size`: how far apart two dots of the picture are there.
vec4 grain(vec3 p, float size, float often) { return textureLod(grainTex, p * often, log2(max(size * often, 1e-6)) + log2(float(SPACE_GRAIN))); }

// Cells of gas rise, spread and sink again within a quarter of an hour. Before a pattern is old the next one takes over.
float boiling(vec3 p, float size, float often) {
    float age = fr.space.y / 1.6, sum = 0.0, all_ = 0.0;
    for (int k = 0; k < 2; ++k) {
        float at = age + 0.5 * float(k), turn = floor(at), share = 1.0 - abs(2.0 * (at - turn) - 1.0);
        vec3 other = fract(vec3(0.381, 0.619, 0.237) * turn + 0.5 * float(k));
        sum += share * (grain(p + other / often, size, often).r - GRAIN_MEAN);
        all_ += share * share;
    }
    return sum / sqrt(all_);  // two patterns at once have less contrast than one
}

// How much brighter or darker than the rest the gas is there: 1 on average.
float surfaceAt(vec3 home, float size) {
    float far = length(home);
    vec3 out_ = home / max(far, 1e-4);
    float outside = smoothstep(0.30, 0.62, far);  // what was deep inside has neither cells nor spots
    float cells = boiling(home, size, 3.6), fine = boiling(home.yzx, size, 9.7);
    vec4 wide = grain(home, size, 0.55);
    float bright = 1.0 + (0.50 * cells + 0.55 * fine) * mix(0.55, 1.0, outside) + 0.85 * (wide.b - 0.5) + 0.55 * (wide.g - 0.35);
    for (int k = 0; k < SPOTS && outside > 0.0; ++k) {
        vec3 to = out_ - SPOT[k].xyz;
        float away = length(to) / SPOT[k].w;
        if (away > 4.0) continue;
        vec3 way = to / max(length(to), 1e-5);
        float edge = away + 0.50 * (grain(home, size, 3.1).b - 0.5) + 0.12 * (grain(home, size, 9.0).a - 0.5);
        float streaks = grain(way + 0.11 * float(k), size / SPOT[k].w, 1.3).a;  // from the middle out
        float dark = mix(0.08, 0.22 + 0.75 * streaks, smoothstep(0.40, 0.50, edge + 0.3 * (streaks - 0.5)));
        float around = grain(home, size, 2.3).g * exp(-0.22 * edge * edge);  // the net of fields that holds a spot shines
        bright = mix(bright * (1.0 + 1.5 * around * outside), dark, (1.0 - smoothstep(0.84, 1.04, edge + 0.4 * (streaks - 0.5))) * outside);
    }
    return max(bright, 0.03);
}
// Thin gas: threads that are drawn out with it. `share`: how opaque it is, which they change as well.
float strandsAt(vec3 home, float size, float calm, inout float share) {
    // Where next to nothing is there, single particles would show.
    float net = (0.60 * grain(home, size, 0.9).g + 0.40 * grain(home.zxy, size, 2.3).g - 0.45) * smoothstep(0.03, 0.30, share) * (1.0 - 0.8 * calm);
    share = clamp(share * (1.0 + 2.2 * net * (1.0 - share)), 0.0, 1.0);
    return max(1.0 + 2.6 * net, 0.05);
}
// Darker is cooler, and so redder.
vec3 tinted(float bright) { return pow(vec3(bright), vec3(0.75, 1.20, 1.85)); }

// The thin and hot air of the stars that are whole: a red rim, flames that stand on it, and pale rays that go far out. It
// is only seen where the star itself is not in the way.
vec3 airAt(vec3 ray, float dots) {
    vec3 light = vec3(0.0);
    for (uint k = 0u; k < uint(fr.space.z); ++k) {
        float whole_ = fr.starLook[k].x, radius = fr.star[k].w;
        vec3 to = fr.star[k].xyz - fr.camPos.xyz;
        float along = dot(to, ray);
        vec3 off = (ray * along - to) / radius;
        float b = length(off), high = max(b - RIM, 0.0);
        if (whole_ <= 0.0 || along <= 0.0) continue;
        // From afar it is a bright point, and an eye sees that wider than it is. In dp:
        float size = 0.5 * fr.camPos.w * fr.output_.y * radius / (along * fr.output_.z), out_ = b * size;
        light += (whole_ * (1.0 - smoothstep(6.0, 40.0, size))) * vec3(1.0, 0.66, 0.36) * (1.3 / (1.0 + 0.10 * out_ * out_) * exp(-0.03 * out_));
        if (b > 6.0) continue;
        vec3 way = off / max(b, 1e-4);
        float size_ = dots * along / radius, turn_ = size_ / max(b, 0.5);
        // Rays: what is along one way from the star has the same pattern.
        float rays = 0.65 * grain(way + 0.013 * fr.space.y, turn_, 0.55).b + 0.35 * grain(way.zxy, turn_, 1.7).b;
        rays = smoothstep(0.30, 0.78, rays);
        float inner = exp(-high / 0.10) * 0.55 + exp(-high / 0.38) * (0.05 + 0.34 * rays);
        float outer = (0.02 + 0.13 * rays * rays) / (1.0 + 7.0 * high * high) * (1.0 - smoothstep(3.0, 6.0, b));
        light += whole_ * (vec3(1.0, 0.62, 0.34) * inner + vec3(0.80, 0.86, 1.0) * outer);
        // Flames.
        float tall = 0.012 + 0.22 * smoothstep(0.55, 0.80, grain(way.yzx, turn_, 0.8).b);
        float net = grain(off * (1.0 - 0.35 * high) + 0.02 * fr.space.y, size_, 1.6).g;
        float flame = smoothstep(0.30, 0.75, net) * exp(-high / tall) * smoothstep(0.0, 0.01, high + 0.01);
        light += whole_ * vec3(1.6, 0.30, 0.10) * (1.1 * flame + 1.2 * exp(-high / 0.012));
    }
    return light;
}

// The surface of a star. It is worked out for the place that matter had when its star was whole, so grain and spots go where
// the matter goes: they turn with it, are drawn out with it, and blur where matter from all over is mixed. Needs
// render_common.glsl, and grainTex from space_grain.comp.
const float GRAIN_MEAN = 0.45;  // of the pattern of boiling cells

// Spots, mostly in pairs, on either side of the equator: the way to the middle, and how wide, in radii of the star.
const int SPOTS = 14;
const vec4 SPOT[SPOTS] = vec4[SPOTS](
    vec4(-0.9118, -0.3319, 0.2419, 0.070), vec4(-0.8325, -0.5202, 0.1908, 0.042), vec4(-0.8595, -0.4192, 0.2924, 0.020),
    vec4(-0.3253, -0.8937, -0.3090, 0.085), vec4(-0.1177, -0.9587, -0.2588, 0.048), vec4(-0.2100, -0.9097, -0.3584, 0.024),
    vec4(0.4636, -0.8030, 0.3746, 0.050), vec4(0.5950, -0.7348, 0.3256, 0.034), vec4(0.9192, 0.3345, 0.2079, 0.080),
    vec4(0.8283, 0.5379, 0.1564, 0.055), vec4(0.2532, 0.9448, -0.2079, 0.058), vec4(0.1029, 0.9794, -0.1736, 0.030),
    vec4(-0.6040, 0.7198, 0.3420, 0.066), vec4(-0.7637, 0.5755, 0.2924, 0.042));

// Fields that reach from one spot to the next hold arcs of glowing gas above them. The way to the middle of each, how far
// apart its feet are, and which way one lies from the other. The last ones are large, dull and nowhere near a spot.
const int ARCS = 11;
const vec4 ARC[ARCS] = vec4[ARCS](
    vec4(-0.8770, -0.4284, 0.2176, 0.19), vec4(-0.2229, -0.9320, -0.2857, 0.20), vec4(0.5309, -0.7712, 0.3512, 0.15),
    vec4(0.8795, 0.4391, 0.1834, 0.21), vec4(0.1786, 0.9651, -0.1914, 0.16), vec4(-0.6881, 0.6517, 0.3192, 0.20),
    vec4(0.5928, 0.5718, 0.5672, 0.40), vec4(-0.5365, 0.2293, 0.8121, 0.34), vec4(-0.7219, -0.6084, -0.3297, 0.46),
    vec4(0.3946, 0.2300, -0.8896, 0.42), vec4(-0.9690, 0.2466, -0.0146, 0.44));
const vec3 ALONG[ARCS] = vec3[ARCS](
    vec3(0.3766, -0.8941, -0.2426), vec3(0.9298, -0.2913, 0.2248), vec3(0.8428, 0.4371, -0.3141), vec3(-0.3972, 0.8897, -0.2252),
    vec3(-0.9513, 0.2191, 0.2171), vec3(-0.7230, -0.6534, -0.2246), vec3(-0.4730, -0.3228, 0.8198), vec3(-0.8427, -0.0940, -0.5302),
    vec3(0.6893, -0.5905, -0.4197), vec3(0.8782, -0.3791, 0.2915), vec3(-0.1551, -0.6536, -0.7408));

// `size`: how far apart two dots of the picture are there.
vec4 grain(vec3 p, float size, float often) { return textureLod(grainTex, p * often, log2(max(size * often, 1e-6)) + log2(float(SPACE_GRAIN))); }

// Cells of gas rise, spread and sink again within a quarter of an hour. Before a pattern is old the next one takes over.
float boiling(vec3 p, float size, float often) {
    float age = fr.space.y / GRAIN_LIFE, sum = 0.0, all_ = 0.0;
    for (int k = 0; k < 2; ++k) {
        float at = age + 0.5 * float(k), turn = floor(at), share = 1.0 - abs(2.0 * (at - turn) - 1.0);
        vec3 other = fract(vec3(0.381, 0.619, 0.237) * mod(turn, float(GRAIN_TURNS)) + 0.5 * float(k));
        sum += share * (grain(p + other / often, size, often).r - GRAIN_MEAN);
        all_ += share * share;
    }
    return sum / sqrt(all_) * (1.0 - 0.8 * fr.space.w);  // two patterns at once have less contrast than one
}

// Swirls and threads of gas that is stirred up. However far it has been drawn out, they are about as large in the picture,
// and more of them show up from nearby. Means are taken off. `even`: 1 where it is drawn out the same both ways. Where it is
// drawn out far one way only, all that would be left of them are hairs. `many`: how many there are from top to bottom.
vec4 swirlsAt(vec3 home, float size, float even, float many) {
    float level = log2(clamp(many / (size * fr.output_.y), 0.25, 32.0)), low = floor(level), next = level - low;
    vec4 a = grain(home + 0.37 * low, size, exp2(low)), b = grain(home + 0.37 * (low + 1.0), size, 2.0 * exp2(low));
    return (mix(a, b, next) - vec4(GRAIN_MEAN, 0.42, 0.5, 0.5)) * (mix(0.25, 1.0, smoothstep(0.05, 0.45, even)) / sqrt(next * next + (1.0 - next) * (1.0 - next)));
}

// How much brighter or darker than the rest the gas is there: 1 on average. `calm`: 1 as long as it lies where it belongs in
// its star. Only there cells and spots last. `deep`: 1 where the star is cut open. Its core flickers, light seeps out through
// the calm layers around it, and the outer third boils.
float surfaceAt(vec3 home, float size, vec4 swirls, float calm, float deep) {
    float far = length(home);
    if (calm * deep > 0.5) {
        float core = 1.0 - smoothstep(0.16, 0.30, far), boils = smoothstep(0.62, 0.78, far);
        float seeps = grain(home / max(far, 0.05), size / max(far, 0.05), 1.3).b + grain(home, size, 1.1).b - 1.0;
        return max(1.0 + 0.35 * core * boiling(home, size, 7.0) + 0.45 * (1.0 - core) * (1.0 - boils) * seeps +
                   boils * (0.75 * boiling(home, size, 2.3) + 0.35 * boiling(home.yzx, size, 6.1)), 0.03);
    }
    vec3 out_ = home / max(far, 1e-4);
    float outside = smoothstep(0.30, 0.62, far);  // what was deep inside has neither cells nor spots
    vec4 wide = grain(home, size, 0.55);
    float bright = 1.0 + (1.0 - calm) * (1.1 * swirls.b + 0.9 * swirls.g) + 0.85 * (wide.b - 0.5) + 0.55 * (wide.g - 0.35);
    if (calm > 0.0) bright += calm * (0.50 * boiling(home, size, 3.6) + 0.55 * boiling(home.yzx, size, 9.7)) * mix(0.55, 1.0, outside);
    for (int k = 0; k < SPOTS && outside * calm > 0.0; ++k) {
        vec3 to = out_ - SPOT[k].xyz;
        float away = length(to) / SPOT[k].w;
        if (away > 4.0) continue;
        vec3 way = to / max(length(to), 1e-5);
        float edge = away + 0.50 * (grain(home, size, 3.1).b - 0.5) + 0.12 * (grain(home, size, 9.0).a - 0.5);
        float streaks = grain(way + 0.11 * float(k), size / SPOT[k].w, 1.3).a;  // from the middle out
        float dark = mix(0.08, 0.22 + 0.75 * streaks, smoothstep(0.40, 0.50, edge + 0.3 * (streaks - 0.5)));
        float around = grain(home, size, 2.3).g * exp(-0.22 * edge * edge);  // the net of fields that holds a spot shines
        bright = mix(bright * (1.0 + 1.5 * around * outside * calm), dark, (1.0 - smoothstep(0.84, 1.04, edge + 0.4 * (streaks - 0.5))) * outside * calm);
    }
    return max(bright, 0.03);
}
// Thin gas: threads that are drawn out with it. `share`: how opaque it is, which they change as well.
float strandsAt(vec4 swirls, float calm, inout float share) {
    // Where next to nothing is there, single particles would show.
    float net = (0.45 * swirls.g + 0.90 * swirls.b) * smoothstep(0.03, 0.30, share) * (1.0 - 0.8 * calm);
    share = clamp(share * (1.0 + 2.0 * net * (1.0 - share)), 0.0, 1.0);
    return max(1.0 + 1.7 * net, 0.05);
}
// Darker is cooler, and so redder. `hot`: 0 like the Sun, 1 so hot that it stays almost white.
vec3 tinted(float bright, float hot) { return pow(vec3(bright), mix(vec3(0.75, 1.20, 1.85), vec3(0.45, 1.00, 1.50), hot)); }

// Stars as star_fit.comp has found them, STAR_VECS each: the middle and how whole it is. The way back to where matter was at
// first, a row each, with how much shorter that makes things, how far in front of the eye it is, and how much a black hole
// before it stretches it. Where its middle is seen, how a black hole stretches it there, and where what is left of it is seen.
layout(std430, set = 0, binding = 8) readonly buffer FitBlock { vec4 fit[]; };
float starDepth(uint k) { return fit[k * STAR_VECS + 2u].w; }
vec3 toHome(uint o, vec3 v) { return vec3(dot(fit[o + 1u].xyz, v), dot(fit[o + 2u].xyz, v), dot(fit[o + 3u].xyz, v)); }

// What is seen of a star where a ray passes it, as long as it is whole.
struct Air {
    float calm;    // how far the star, as long as it is whole, reaches over the dot, 0 to 1
    float disc;    // how much of the dot its disc takes up
    float facing;  // how squarely that is looked at there, 1 in the middle, 0 at the rim
    vec3 home;     // which of its matter should be there
    float deep;    // 1 where the star is cut open and one looks at its inside
    float bare;    // 1 where the half that is taken away was, and nothing is behind it
    vec3 around;   // light of its thin and hot air: a red rim, a glow and pale rays that go far out
    vec3 over;     // arcs of gas, which stand above the disc as well
};
// `ray`: the way the light seems to come, `dots`: how far apart two dots of the picture are.
Air airAt(uint k, vec3 ray, float dots) {
    Air air = Air(0.0, 0.0, 0.0, vec3(0.0), 0.0, 0.0, vec3(0.0), vec3(0.0));
    uint o = k * STAR_VECS;
    vec3 color = fr.starColor[k].rgb, to = fit[o + 6u].xyz - fr.camPos.xyz;
    // From afar it is a bright point, and an eye sees that wider than it is. In dp:
    float along = dot(to, ray), radius = fr.star[k].w;
    if (along > 0.0) {
        float wide = 0.5 * fr.camPos.w * fr.output_.y / (along * fr.output_.z), out_ = length(ray * along - to) * wide;
        if (out_ < 200.0) air.around = (fr.starColor[k].w * (1.0 - smoothstep(6.0, 40.0, wide * radius))) * mix(color, vec3(1.0), 0.25) * (2.4 / (1.0 + 0.10 * out_ * out_) * exp(-0.03 * out_));
    }
    float whole_ = fit[o].w, rim = fr.starLook[k].z;
    to = fit[o + 4u].xyz - fr.camPos.xyz;
    along = dot(to, ray);
    vec3 off = ray * along - to;
    if (whole_ <= 0.0 || along <= 0.0 || dot(off, off) > 160.0 * radius * radius) return air;
    // Back to the straight way, as if no black hole had bent the light, and then to how the star was when it was round.
    vec2 flat_ = vec2(dot(off, fr.camRight.xyz), dot(off, fr.camUp.xyz));
    flat_ = vec2(dot(fit[o + 5u].xy, flat_), dot(fit[o + 5u].zw, flat_));
    off = fr.camRight.xyz * flat_.x + fr.camUp.xyz * flat_.y;
    vec3 eye = toHome(o, fr.camPos.xyz - fit[o].xyz), ahead = toHome(o, off) - eye;
    float far = length(ahead);
    ray = ahead / far;
    along = -dot(eye, ray);
    off = eye + ray * along;
    float b = length(off), high = max(b - rim, 0.0), size = dots * length(to) * fit[o + 1u].w * fit[o + 3u].w;
    if (b > 6.0) return air;
    air.calm = whole_ * (1.0 - smoothstep(1.2, 1.6, b));
    air.disc = 1.0 - smoothstep(-0.8, 0.8, (b - rim) / size);
    air.facing = sqrt(max(1.0 - b * b / (rim * rim), 0.0));
    air.home = off - ray * (rim * air.facing);
    float there = whole_;
    if (cutOpen()) {
        // How high above the plane of the cut the ray begins, and how much it falls on its way.
        float top = aboveCut(fr.camPos.xyz), fall = (top - aboveCut(fit[o].xyz + fr.camRight.xyz * flat_.x + fr.camUp.xyz * flat_.y)) / far;
        there *= smoothstep(-0.04, 0.04, (along * fall - top) * fit[o + 1u].w);  // the air of that half is gone as well
        if (top > fall * (along - rim * air.facing)) {
            // Its skin is not there any more. One looks at the plane, if that is met inside the star.
            bool met = fall > 1e-6 && top > 0.0;
            air.home = eye + ray * (met ? min(top / fall, along + 2.0) : along);
            air.disc = met ? 1.0 - smoothstep(-0.8, 0.8, (length(air.home) - rim) / size) : 0.0;
            air.facing = 1.0;
            air.deep = 1.0;
            air.bare = 1.0 - air.disc;
        }
    }
    vec3 way = off / max(b, 1e-4);
    if (fr.starLook[k].y > 0.5) {
        eye = -eye.zxy;
        way = -way.zxy;
        ray = -ray.zxy;
        air.home = -air.home.zxy;
    }
    // Rays: what is along one way from the star has the same pattern.
    float turn = 6.2831853 / (GRAIN_LIFE * float(GRAIN_TURNS)) * fr.space.y, turn_ = size / max(b, 0.5);
    vec3 sway = vec3(cos(turn), sin(turn), 0.0) * (0.05 * (1.0 - fr.space.w));
    float rays = 0.65 * grain(way + sway, turn_, 0.55).b + 0.35 * grain(way.zxy, turn_, 1.7).b;
    rays = smoothstep(0.30, 0.78, rays);
    float inner = exp(-high / 0.08) * 0.36 + exp(-high / 0.38) * (0.04 + 0.28 * rays);
    float outer = (0.01 + 0.07 * rays * rays) / (1.0 + 7.0 * high * high) * (1.0 - smoothstep(3.0, 6.0, b));
    air.around += there * (mix(color, vec3(1.0, 0.72, 0.50), 0.35) * inner + vec3(0.80, 0.86, 1.0) * outer);
    // The lowest of the air is a red seam with short tongues.
    float tongues = grain(way + sway, turn_, 3.0).a, low = 0.006 + 0.020 * smoothstep(0.45, 0.75, tongues);
    air.around += there * vec3(1.4, 0.32, 0.12) * (0.8 * exp(-high / low));
    if (b > rim + 1.0) return air;
    // Arcs. In front of the disc the ray meets them a little above it.
    float skin = b < rim ? along - air.facing * (rim + 0.05) : 1e9;
    for (int j = 0; j < ARCS; ++j) {
        float apart = ARC[j].w;
        vec3 foot = ARC[j].xyz * (rim - 0.12 * apart), d = (eye + ray * min(dot(foot - eye, ray), skin) - foot) / apart;
        float r2 = dot(d, d);
        if (r2 > 4.0) continue;
        // Between the poles of a magnet, one apart, the lines of the field are where this is the same.
        vec3 one = d + 0.5 * ALONG[j], two = d - 0.5 * ALONG[j];
        float flux = dot(one, ALONG[j]) / max(length(one), 1e-4) - dot(two, ALONG[j]) / max(length(two), 1e-4);
        float line = sqrt(max(1.0 / (flux * flux + 1e-4) - 0.25, 0.0));  // how far from the poles it goes
        float turned = atan(dot(cross(ARC[j].xyz, ALONG[j]), d), dot(ARC[j].xyz, d));
        bool dull = j >= 6;
        vec4 pattern = grain(vec3(0.75 * line, 0.05 * turned, 0.137 * float(j)) + 0.3 * sway, 1.5 * size / apart * (1.0 + line), 1.0);
        float glow = (dull ? smoothstep(0.35, 0.80, pattern.g) : smoothstep(0.50, 0.74, pattern.a)) * exp(-2.2 * max(line - 0.4, 0.0));
        air.over += (there * glow * (1.0 - smoothstep(2.5, 4.0, r2)) * (1.0 - smoothstep(0.0, 0.22, air.facing))) * (dull ? vec3(0.85, 0.20, 0.08) : vec3(1.20, 0.72, 0.34));
    }
    if (b > rim) air.over *= smoothstep(0.0, 0.004 + size, b - rim);
    return air;
}

// A planet beside stars. It goes its way as a heavy point without particles, so all of it is drawn: a ball in the light of the
// stars around it and of black holes that feed. How hot that makes its ground is worked out, and what it looks like comes from
// that: ice, seas and clouds, deserts, bare rock, and close to a star lava. Needs space.glsl and lens.glsl.
const float GLOBE_REACH = 1.25;                                                           // radii that its ball and air take up
float globeCloud(uint k) { return 2.0 * max(fr.globeLook[k].w - 1.0, 0.0); }  // and how much more what a hole has torn of it does

struct Lit {
    vec4 day;      // light that falls on the ground there. w: how much, in that of the Sun from one of its radii away
    vec4 all_;     // the same without a night, on ground right below. rgb: what of it air on the rim sends on to the eye
    vec3 from;     // where most of it comes from
    float faces;   // how much of its day side one sees
    float passes;  // 1 right before the disc of a star
};
// Adds the light of something `wide` across that is at `to` from the planet's middle. It sets little by little.
void shine(vec3 to, float wide, vec3 color, float strength, vec3 up, vec3 way, inout Lit lit) {
    float far = max(length(to), wide), much = strength / (far * far);
    to /= far;
    wide /= far;
    color = mix(color / max(max(color.r, max(color.g, color.b)), 1e-3), vec3(1.0), 0.65);  // an eye gets used to it
    float high = dot(up, to), past = dot(way, to);
    lit.day += much * (high > wide ? high : high < -wide ? 0.0 : (high + wide) * (high + wide) / (4.0 * wide)) * vec4(color, 1.0);
    lit.all_ += much * vec4((smoothstep(-0.25, 0.5, high) + 5.0 * pow(max(past, 0.0), 12.0)) * color, 1.0);
    lit.from += much * to;
    lit.faces += much * (0.5 - 0.5 * past);
    if (past > 0.0) lit.passes = max(lit.passes, 1.0 - smoothstep(0.9, 1.0, length(to - way * past) / wide));
}
vec3 glowOf(float kelvin) {
    vec4 g = sampleRamp(RAMP_BLACKBODY, kelvin / RAMP_MAX_KELVIN);
    return g.rgb * g.w;
}
float highAt(vec3 at, float lod, out vec4 fine) {
    fine = grain(at, lod, 2.9);
    return 0.62 * grain(at, lod, 0.8).b + 0.26 * fine.b + 0.12 * fine.a;
}

// `miss` and `way`: see pastGlobe(), `size`: how far apart two dots are there. a: how much of what is behind it hides, rgb: its
// light, times that.
vec4 globeAt(uint k, vec3 miss, vec3 way, float size) {
    vec4 look = fr.globeLook[k];
    vec3 middle = fr.globe[k].xyz;
    float b = length(miss), cover = clamp(0.5 + (1.0 - b) / size, 0.0, 1.0) * min(2.0 / size, 1.0);
    vec3 rim = miss / max(b, 1.0);
    float deep = sqrt(max(1.0 - dot(rim, rim), 0.0));
    vec3 on = rim - way * deep, up = normalize(rounded(k, on));
    way = normalize(drawnOut(k, way));
    Lit lit = Lit(vec4(0.0), vec4(0.0, 0.0, 0.0, 1e-12), vec3(0.0), 0.0, 0.0);
    for (uint j = 0u; j < uint(fr.space.z); ++j) shine(fr.star[j].xyz - middle, fr.star[j].w, fr.starColor[j].rgb, fr.starLook[j].w, up, way, lit);
    for (uint j = 0u; j < MAX_HOLES && fr.hole[j].w > 0.0; ++j)
        if (fr.holeDisc[j].w > 0.0) shine(fr.hole[j].xyz - middle, 6.0 * fr.hole[j].w, vec3(1.0, 0.86, 0.70), 2e3 * fr.holeDisc[j].w * fr.hole[j].w, up, way, lit);
    float melted = min(look.w, 1.0), torn = max(look.w - 1.0, 0.0);
    float heat = max(5772.0 * pow(lit.all_.w, 0.25), 2600.0 * melted), point = 1.0 - smoothstep(0.5, 1.0, look.x);
    // Far too small to be seen from here it is a point of light, the brighter the more of its day side one sees. Right before a star
    // it is a dark one.
    vec3 dot_ = mix(vec3(0.95, 1.08, 1.30), vec3(1.6, 0.75, 0.30), smoothstep(1400.0, 2600.0, heat)) * mix(max(0.35 + 0.65 * lit.faces / lit.all_.w, melted), 0.02, lit.passes);
    // What a black hole has torn: a loose cloud of glowing crumbs.
    vec3 at = 0.5 * on + look.z * vec3(0.37, 0.61, 0.83);
    vec4 crumbs = vec4(0.0);
    if (torn > 0.0) {
        vec3 in_ = 0.33 * miss + look.z * vec3(0.37, 0.61, 0.83);
        vec4 lumps = grain(in_, log2(0.33 * size), 1.0), bits = grain(in_, log2(0.33 * size), 3.7);
        float much = lumps.b + 0.35 * (bits.a - 0.5), wide = 1.0 + 2.0 * torn * (1.0 - point);
        crumbs.a = smoothstep(0.0, 0.5, torn) * (1.0 - exp(-2.2 * exp(-1.3 * b * b / wide) * smoothstep(0.18, 0.50, much)));
        crumbs.rgb = crumbs.a * mix(glowOf(1350.0 + 2300.0 * smoothstep(0.35, 0.75, much + 0.25 * (bits.g - 0.42)) * exp(-0.7 * b * b / wide)), dot_, point);
    }
    if (point >= 1.0 || torn >= 1.0) return mix(vec4(dot_ * cover, cover), crumbs, torn);
    lit.from /= max(length(lit.from), 1e-12);
    vec3 sun = lit.day.rgb / lit.all_.w;
    // Air and seas carry some of the day's heat to the poles and to the night side, bare rock keeps next to nothing of it. Rock
    // that boils does not get any hotter.
    float warm = 5772.0 * pow(0.25 * lit.all_.w * (1.2 - 0.75 * up.z * up.z), 0.25) + 900.0 * melted;
    float ground = max(min(5772.0 * pow(lit.day.w + 0.012 * lit.all_.w, 0.25), 3500.0), 2600.0 * melted);

    vec4 fine, other;
    float s = log2(0.5 * size), high = highAt(at, s, fine), slope = high - highAt(at + 0.012 * lit.from, s, other);
    float relief = clamp(1.0 + 7.0 * slope, 0.35, 1.8), big = smoothstep(0.05, 0.4, look.y);  // the small ones lose air and water
    // Rock, brighter and redder where it was never hot.
    float dry = smoothstep(285.0, 340.0, warm + 60.0 * (fine.b - 0.5)), burnt = smoothstep(450.0, 800.0, warm);
    vec3 color = mix(mix(vec3(0.40, 0.23, 0.13), vec3(0.60, 0.44, 0.30), smoothstep(0.38, 0.64, high)), mix(vec3(0.035, 0.030, 0.028), vec3(0.125, 0.106, 0.095), smoothstep(0.38, 0.64, high)), max(burnt, 1.0 - big));
    color = mix(mix(vec3(0.10, 0.16, 0.05), vec3(0.34, 0.28, 0.16), smoothstep(0.50, 0.60, high + 0.3 * (fine.g - 0.42))), color, max(dry, 1.0 - big));
    float cold = (1.0 - smoothstep(250.0, 268.0, warm - 90.0 * (high - 0.5) + 20.0 * (fine.b - 0.5))) * big;
    color = mix(color, vec3(0.72, 0.80, 0.88) * (0.85 + 0.5 * (fine.a - 0.5)), cold);
    float sea = (1.0 - smoothstep(0.495, 0.505, high)) * big * (1.0 - smoothstep(300.0, 340.0, warm)) * (1.0 - cold);
    color = mix(color * relief, vec3(0.015, 0.055, 0.13), sea);
    vec3 light = color * sun * 2.6;
    vec3 between_ = lit.from - way;  // nothing is left of that when the star is right behind
    light += sun * sea * 0.8 * pow(max(dot(up, between_) / max(length(between_), 1e-6), 0.0), 600.0);  // the star in the water
    // Lava, in the basins first. The cooler it is the more plates of dark crust drift on it.
    float melts = smoothstep(1350.0, 2300.0, ground), level = mix(0.40, 0.68, melts), full = mix(0.30, 1.0, smoothstep(1500.0, 2700.0, ground));
    float open_ = (1.0 - smoothstep(-0.012, 0.012, high - level)) * smoothstep(1250.0, 1450.0, ground), plates = smoothstep(full, full + 0.16, fine.r + 0.5 * (high - 0.5));
    float stirred = 1.0 + 0.30 * (fine.b - 0.5) + 0.30 * (fine.a - 0.5) + 0.10 * (1.0 - smoothstep(0.0, 0.30, fine.r));
    vec3 lava = glowOf(max(ground, 1850.0) * stirred), crust = 0.35 * light + glowOf(0.70 * ground);
    light = mix(light + glowOf(0.62 * ground), mix(lava, crust, plates), open_);
    // Clouds and air.
    vec3 drift = 0.10 * (fine.gba - vec3(0.42, 0.5, 0.5));
    float air = big * (1.0 - 0.7 * burnt) * (1.0 - melted), clouds = air * (1.0 - dry) * smoothstep(0.50, 0.68, 0.62 * grain(at.yzx + drift, s, 1.1).b + 0.38 * grain(at.zxy + drift, s, 2.7).b);
    light = mix(light, sun * 2.2, 0.9 * clouds);
    vec3 tint = mix(vec3(0.25, 0.50, 1.0), vec3(1.0, 0.55, 0.28), smoothstep(330.0, 700.0, warm)), haze = tint * lit.all_.rgb / lit.all_.w;
    light = mix(light, 0.55 * haze, air * 0.75 * pow(1.0 - deep, 2.5));
    float outside = exp(-max(b - 1.0, 0.0) / 0.024) * min(0.05 / size, 1.0);
    vec4 ball = mix(vec4(light * cover + 0.9 * air * outside * (1.0 - cover) * haze, cover), vec4(dot_ * cover, cover), point);
    // It comes apart where it is lowest first.
    if (torn > 0.0) ball *= smoothstep(-0.12, 0.0, 0.5 * (high + fine.b) - 0.30 - 0.55 * torn);
    return ball + (1.0 - ball.a) * crumbs;
}

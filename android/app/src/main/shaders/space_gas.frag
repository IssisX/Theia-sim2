#version 460
// Gas as if it had a surface, that of a star or one that is stirred up, or as thin clouds.
#include "space.glsl"
#include "star.glsl"
#include "fit.glsl"
layout(location = 0) flat in vec4 vNow;
layout(location = 1) flat in vec4 vNext;
layout(location = 0) out vec4 outColor;

// What a star that is whole is like where a ray passes it.
struct Disc {
    float calm;   // how far it reaches over the dot, 0 to 1
    float disc;   // how much of the dot its disc takes up
    vec3 home;    // which of its matter should be there
    float deep;   // 1 where the star is cut open and one looks at its inside
};
Disc discOf(uint o, vec2 at, vec3 home, float z, out float fits) {
    vec4 eye = fit[o + 7u], ahead = fit[o + 8u] + fit[o + 9u] * at.x + fit[o + 10u] * at.y, more = fit[o + 11u];
    Past p = pastStar(eye.xyz, ahead.xyz);
    Disc d = Disc(0.0, 0.0, vec3(0.0), 0.0);
    fits = -1.0;
    if (p.along <= 0.0 || p.b >= 1.6) return d;
    float rim = more.x, facing = sqrt(max(1.0 - p.b * p.b / (rim * rim), 0.0)), to = p.along - rim * facing, half_ = 0.8 * eye.w * dotAngle();
    d.calm = fit[o].w * (1.0 - smoothstep(1.2, 1.6, p.b));
    d.disc = 1.0 - smoothstep(-half_, half_, p.b - rim);
    if (cutOpen()) {
        // How high above the plane of the cut the ray begins, and how much it falls on its way.
        float top = aboveCut(fr.camPos.xyz), fall = (top - ahead.w) / p.far;
        if (top > fall * to) {
            // Its skin is not there any more. One looks at the plane, if that is met inside the star.
            bool met = fall > 1e-6 && top > 0.0;
            to = met ? min(top / fall, p.along + 2.0) : p.along;
            d.disc = met ? 1.0 - smoothstep(-half_, half_, length(eye.xyz + p.ray * to) - rim) : 0.0;
            d.deep = 1.0;
        }
    }
    d.home = eye.xyz + p.ray * to;
    // Where another star has struck, or has come between, there is other gas than there should be, and it looks stirred,
    // while the rest of the star is still whole. So where two of them cover each other, the gas tells whose it is.
    float other = length(home - d.home);
    d.calm *= 1.0 - smoothstep(0.28, 0.50, other * (1.0 - 0.5 * d.deep));
    fits = d.calm / (0.05 + other + abs(z - more.z * to / p.far) / more.y);
    return d;
}

// Where in its star the gas beside a dot was at first, or `here` if there is none.
vec3 homeBeside(vec2 uv, vec3 here) {
    vec4 h = textureLod(homeTex, uv, 0.0);
    return h.a > 0.002 ? h.xyz / h.a : here;
}

void main() {
    vec2 uv = placeOf(gl_FragCoord.xy);
    vec4 g = textureLod(gasTex, uv, 0.0);
    float z = g.a > 1e-3 ? textureLod(depthTex, uv, 0.0).r / g.a : 1e6;
    bool some = z > pc.from && z <= pc.to, much = some && g.a >= 0.002 && fr.mode.x == VIEW_THERMAL;
    outColor = some ? g : vec4(0.0);
    // All four dots of a block go on, or none, as they tell each other how fast things change from one to the next.
    vec2 other = 1.0 - 2.0 * fract(floor(gl_FragCoord.xy) * 0.5) * 2.0;
    float any_ = much ? 1.0 : 0.0;
    any_ = max(any_, any_ + other.x * dFdxFine(any_));
    any_ = max(any_, any_ + other.y * dFdyFine(any_));
    if (any_ < 0.5) {
        if (!some) discard;
        return;
    }

    vec3 home = textureLod(homeTex, uv, 0.0).xyz / max(g.a, 1e-4);
    vec2 at = fromMiddle(uv);
    Disc star = Disc(0.0, 0.0, vec3(0.0), 0.0);
    vec2 sums = vec2(0.0);
    float most = 0.0, all_ = 0.0;
    for (uint k = 0u; k < uint(fr.space.z); ++k) {
        float far = starDepth(k), fits;
        if (far <= pc.from || far > pc.to || fit[k * STAR_VECS].w <= 0.0) continue;
        Disc one = discOf(k * STAR_VECS, at, home, z, fits);
        if (fits < 0.0) continue;
        if (fits > most || (fits == most && one.disc >= star.disc)) star = one;
        most = max(most, fits);
        fits *= fits;
        sums += fits * vec2(one.calm, one.disc);
        all_ += fits;
    }
    if (all_ > 0.0) {
        star.calm = sums.x / all_;
        star.disc = sums.y / all_;
    }
    // Where gas came from is known only as finely as there are particles. As long as that agrees with a star that is whole,
    // it is where that says. How deep one looks into the star does not matter.
    float aside = length(home - star.home * clamp(dot(home, star.home) / max(dot(star.home, star.home), 1e-6), 0.7, 1.1));
    float whole = smoothstep(0.0, 0.3, star.calm) * (1.0 - smoothstep(0.10, 0.28, aside));
    home = mix(home, star.home, whole);
    vec3 right = dFdx(home), down = dFdy(home);
    if (!much) return;
    if (whole < 1.0) {
        // How fast that changes decides how large the swirls of stirred gas are. Told from one dot to the next it would be
        // another one in each block of 2 x 2 dots. Close by, where a particle is many dots wide, it changes by less within a few
        // dots than this picture can hold. So it is told from about as far away as half a particle.
        float far = max(min(0.5 * sqrt(fr.gas.y * fr.replay.z) / (z * dotAngle()), 0.05 / pc.texel.y), 4.0), share = (1.0 - whole) / (2.0 * far);
        vec2 there = far * pc.texel;
        vec3 here = textureLod(homeTex, uv, 0.0).xyz / g.a;
        right = right * whole + (homeBeside(uv + vec2(there.x, 0.0), here) - homeBeside(uv - vec2(there.x, 0.0), here)) * share;
        down = down * whole + (homeBeside(uv + vec2(0.0, there.y), here) - homeBeside(uv - vec2(0.0, there.y), here)) * share;
    }
    // How far apart two dots are there: the most, and how much less across that.
    float a = dot(right, right), b = dot(down, down), c = dot(right, down), sum = 0.5 * (a + b), apart = sqrt(0.25 * (a - b) * (a - b) + c * c);
    float size = max(sqrt(sum + apart), 1e-6), even = sqrt(max(sum - apart, 0.0) / max(sum + apart, 1e-12)), lod = log2(size);

    // Where there is enough of it gas looks as if it had a surface. That of a star ends in a sharp rim, and the few particles
    // farther out are no more than a haze.
    float calm = star.calm, thick = -log(max(1.0 - g.a, 5e-4)), solid = max(smoothstep(0.8, 1.9, thick), calm * star.disc * smoothstep(0.02, 0.15, g.a));
    float thin = g.a * mix(1.0, 0.35 * g.a, calm);
    vec3 color = g.rgb / g.a;
    float hot = smoothstep(0.35, 0.95, color.b / max(color.r, 1e-3));
    color *= mix(vec3(1.0), vec3(0.8, 0.45, 0.25), calm * (1.0 - solid));
    // At the edge of stirred gas one looks into less of it, and so into cooler gas that lies higher: flames.
    vec3 flames = mix(vec3(0.85, 0.20, 0.15), vec3(1.0, 0.46, 0.17), smoothstep(0.02, 0.45, thick));
    color *= mix(mix(flames, vec3(1.0), smoothstep(0.1, 2.6, thick)), vec3(1.0), calm);
    vec4 swirls = vec4(0.0);
    if (min(calm, solid) < 1.0) swirls = swirlsAt(home, lod, even, mix(2.2, 5.0, solid) * pc.texel.y / size);
    float strands = strandsAt(swirls, calm, thin), surface = 1.0;
    if (star.deep > 0.5) home = star.home;
    if (solid > 0.0) {
        if (calm * star.deep > 0.5) surface = insideAt(home, lod, vNow, vNext);
        else surface = surfaceAt(home, lod, swirls, calm, vNow, vNext);
    }
    color *= mix(tinted(strands, hot), tinted(surface, hot), solid);
    float share = mix(thin, 1.0, solid);
    outColor = vec4(color * share, share);
}

#version 460
// Gas as if it had a surface, that of a star or one that is stirred up, or as thin clouds.
#include "space.glsl"
#include "star.glsl"
#include "fit.glsl"
layout(location = 0) out vec4 outColor;

// The boiling of stars: where each of the two patterns is taken from, and how much it counts. Old ones make room for new ones.
void boilingNow(out vec4 now, out vec4 next, out vec2 flows) {
    vec4 set[2];
    for (int k = 0; k < 2; ++k) {
        float age = fr.space.y / GRAIN_LIFE + 0.5 * float(k), turn = floor(age);
        set[k] = vec4(fract(vec3(0.381, 0.619, 0.237) * mod(turn, float(GRAIN_TURNS)) + 0.5 * float(k)), 1.0 - abs(2.0 * (age - turn) - 1.0));
        flows[k] = age - turn - 0.5;
    }
    float all_ = (1.0 - 0.8 * fr.space.w) / sqrt(set[0].w * set[0].w + set[1].w * set[1].w);  // two patterns at once have less contrast than one
    now = vec4(set[0].xyz, set[0].w * all_);
    next = vec4(set[1].xyz, set[1].w * all_);
}

// What a star that is whole is like where a ray passes it.
struct Disc {
    float calm;   // how far it reaches over the dot, 0 to 1
    float disc;   // how much of the dot its disc takes up
    vec3 home;    // which of its matter should be there
    float deep;   // 1 where the star is cut open and one looks at its inside
    float far;    // how far ahead that is
    float size;   // radius of the star
    float hides;  // how much of what is behind it one does not see, as far as the star is whole
    vec2 wall;    // which way to the rim that its gas ends at, as long as there is room on this side of it: 1 for mixedUpTo()
    float away;   // how many dots away that is
};
// So far from a rim, in dots, the pictures of the gas hold some of both sides: one and a half of their own.
float mixedUpTo() { return 1.5 * fr.target.y * fr.soft.w; }
Disc discOf(uint o, vec2 at, vec3 home, float z, out float fits) {
    vec4 eye = fit[o + 7u], ahead = fit[o + 8u] + fit[o + 9u] * at.x + fit[o + 10u] * at.y, more = fit[o + 11u];
    Past p = pastStar(eye.xyz, ahead.xyz, outlineAt(o, at));
    Disc d = Disc(0.0, 0.0, vec3(0.0), 0.0, 0.0, more.y, 0.0, vec2(0.0), 1e6);
    fits = -1.0;
    if (p.along <= 0.0 || p.b >= 1.6) return d;
    float rim = more.x, facing = sqrt(max(1.0 - p.b * p.b / (rim * rim), 0.0)), front = fit[o + 4u].w, middle = middleOf(p, rim), to = middle - rim * front * facing, half_ = 0.8 * eye.w * dotAngle();
    vec3 off = p.off;
    if (fit[o + 13u].w > 0.0) {
        // Of a star that is bent this is a first guess, right in the middle and at its rim. In between, where it meets its shape. The rim of
        // that is close to the one that is seen: so far toward it that counts.
        float much = min(p.b * p.b / (rim * rim), 1.0);
        much *= much;
        off *= mix(1.0, p.inner, much * much);
        for (int n = 0; n < 2; ++n) {
            vec3 there = off + p.ray * (to - p.along);
            float far = max(length(there), 1e-6), falls = (p.along - to) / far;
            to += (far - rim * reachOf(o, there / far)) * falls / (falls * falls + 0.05);
        }
        front = mix(front, clamp((middle - to) / (rim * max(facing, 0.05)), 0.4, 2.0), smoothstep(0.1, 0.4, facing));
    }
    d.calm = fit[o].w * (1.0 - smoothstep(1.2, 1.6, p.b)) * mix(1.0, p.firm, smoothstep(0.75, 0.92, p.b / rim));
    d.disc = 1.0 - smoothstep(-half_, half_, p.b - rim);
    // On the side where another star has struck there is no rim any more, and none is seen where gas lies well before it.
    float ends = smoothstep(-0.5, -0.3, dot(p.off, fit[o + 12u].xyz) / max(p.b * p.wide, 1.0) - fit[o + 12u].w) * smoothstep(0.7, 0.95, fit[o].w) * smoothstep(0.2, 0.6, p.firm);
    ends *= smoothstep(-0.40, -0.25, (1.005 * z - to / p.far) / d.size + 0.35 * fit[o + 13u].w);  // that of one that is bent is known less well
    d.away = ends > 0.0 ? abs(p.b - rim) / (eye.w * dotAngle()) + 0.05 * (1.0 - ends) / pc.texel.y : 1e6;
    vec2 way = vec2(dot(p.off, fit[o + 9u].xyz), dot(p.off, fit[o + 10u].xyz)) * pc.texel;
    d.wall = way / max(length(way), 1e-9) * (p.b < rim ? min(0.5 * rim / (eye.w * dotAngle() * mixedUpTo()), 1.0) : -1.0);
    if (cutOpen()) {
        // How high above the plane of the cut the ray begins, and how much it falls on its way.
        float top = aboveCut(fr.camPos.xyz), fall = -ahead.w / p.far;
        if (top > fall * to) {
            // Its skin is not there any more. One looks at the plane, if that is met inside the star.
            bool met = fall > 1e-6 && top > 0.0;
            to = met ? min(top / fall, p.along + 2.0) : p.along;
            vec3 there = eye.xyz + p.ray * to;
            float far = max(length(there), 1e-6);
            d.disc = met ? 1.0 - smoothstep(-half_, half_, far / reachOf(o, there / far) - rim) : 0.0;
            d.deep = 1.0;
        }
    }
    d.home = (d.deep > 0.5 ? p.off : off) + p.ray * (to - p.along);
    if (d.deep < 0.5) d.home *= max(p.b, rim) / max(length(d.home), 1e-6);  // its surface was round once
    d.far = to / p.far;
    d.hides = d.disc * fit[o].w;
    // Where another star has struck, or has come between, there is other gas than there should be, and it looks stirred,
    // while the rest of the star is still whole. So where two of them cover each other, the gas tells whose it is. Gas high above
    // the surface is not that surface, even if it came from right there.
    float other = length(home - d.home), high = (1.0 - d.deep) * (length(vec2(min(p.b, rim), max(middle - 1.005 * z * p.far, 0.0) / front)) - rim), bent = fit[o + 13u].w;
    d.calm *= (1.0 - smoothstep(0.28, 0.50, other * (1.0 - 0.5 * d.deep))) * (1.0 - smoothstep(0.05 + 0.10 * bent, 0.18 + 0.15 * bent, high));
    fits = d.disc > 0.5 ? fit[o].w / (0.05 + other) : d.calm / (0.05 + other + abs(z - d.far) / d.size);
    return d;
}

// Where in its star the gas beside a dot was at first, or `here` if there is none.
vec3 homeBeside(vec2 uv, vec3 here) {
    vec4 h = textureLod(homeTex, uv, 0.0);
    return h.a > 0.002 ? h.xyz / h.a : here;
}
// How fast that changes from dot to dot along one way, told from `far` dots on the one side, x, and on the other. Where other gas begins
// on one of them, from another place, the other one has the say.
vec3 changeAlong(vec2 uv, vec2 way, vec2 far, vec3 here) {
    vec4 a = textureLod(homeTex, uv + way * far.x, 0.0), b = textureLod(homeTex, uv - way * far.y, 0.0);
    vec3 on = (a.xyz / max(a.a, 0.002) - here) / far.x, back = (here - b.xyz / max(b.a, 0.002)) / far.y;
    vec2 says = far * vec2(greaterThan(vec2(a.a, b.a), vec2(0.002))) / (vec2(dot(on, on), dot(back, back)) + 1e-9);
    return (on * says.x + back * says.y) / max(says.x + says.y, 1e-9);
}

// How far apart two dots are there: the most, and how much less across that.
vec2 apartIn(vec3 right, vec3 down) {
    float a = dot(right, right), b = dot(down, down), c = dot(right, down), sum = 0.5 * (a + b), more = sqrt(0.25 * (a - b) * (a - b) + c * c);
    return vec2(max(sqrt(sum + more), 1e-6), sqrt(max(sum - more, 0.0) / max(sum + more, 1e-12)));
}

// Lays the sparks of this layer and its gas over each other. Those within the skin of the gas shine through it, and before gas that is `thick`,
// from 0 to 1, they are only glints, or a crowd of them would cover it.
void lay(vec4 gas, float thick, float z, vec2 uv) {
    vec4 spark = textureLod(sparkTex, uv, 0.0);
    if (spark.a > 1e-3) {
        float far = textureLod(sparkDepthTex, uv, 0.0).r / spark.a;
        if (far > pc.from && far <= pc.to) {
            spark *= (1.0 - gas.a * smoothstep(-1.0, 1.5, (far - z) / fr.spark.y)) * mix(1.0, 0.30, smoothstep(0.35, 0.95, thick));
            gas = spark + (1.0 - spark.a) * gas;
        }
    }
    outColor = gas;
}

void main() {
    vec2 uv = placeOf(gl_FragCoord.xy);
    vec4 g = textureLod(gasTex, uv, 0.0);
    float z = g.a > 1e-3 ? textureLod(depthTex, uv, 0.0).r / g.a : 1e6;
    bool some = z > pc.from && z <= pc.to, much = some && g.a >= 0.002, heat = fr.mode.x == VIEW_THERMAL;
    // All four dots of a block go on, or none, as they tell each other how fast things change from one to the next.
    vec2 other = 1.0 - 2.0 * fract(floor(gl_FragCoord.xy) * 0.5) * 2.0;
    float any_ = much ? 1.0 : 0.0;
    any_ = max(any_, any_ + other.x * dFdxFine(any_));
    any_ = max(any_, any_ + other.y * dFdyFine(any_));
    if (any_ < 0.5) {
        lay(some ? g : vec4(0.0), 0.0, z, uv);
        return;
    }

    vec3 home = textureLod(homeTex, uv, 0.0).xyz / max(g.a, 1e-4);
    vec2 at = fromMiddle(uv), wall;
    Disc star;
    float most, doubt, away, next, mixed = mixedUpTo();  // how far it is to the nearest rim, and to the one after that
    for (int look = 0; look < 2; ++look) {
        star = Disc(0.0, 0.0, vec3(0.0), 0.0, 0.0, 1.0, 0.0, vec2(0.0), 1e6);
        most = doubt = 0.0;
        away = next = 1e6;
        wall = vec2(0.0);
        for (uint k = 0u; k < uint(fr.space.z); ++k) {
            float far = starDepth(k), reach = STAR_REACH * fit[k * STAR_VECS + 11u].y, fits;
            if (far + reach <= pc.from || far - reach > pc.to || fit[k * STAR_VECS].w <= 0.0) continue;
            Disc one = discOf(k * STAR_VECS, at, home, z, fits);
            next = min(next, max(away, one.away));
            wall = one.away < away ? one.wall : wall;
            away = min(away, one.away);
            if (fits < 0.0) continue;
            // Of two stars one sees the one that is met first. Its gas may by chance come from the same part of its star as that of the
            // other one would. Only close to where they cut each other the gas tells whose it is, and what neither of them is sure of
            // looks stirred.
            float first = star.disc < 0.5 ? 1.0 : one.disc < 0.5 ? 0.0 : smoothstep(-0.1, 0.1, (star.far - one.far) / min(star.size, one.size));
            float ours = fits * (1.0 - star.hides * (1.0 - first)), theirs = most * (1.0 - one.hides * first);
            float close = min(ours, theirs) / max(max(ours, theirs), 1e-9), share = close * close / (1.0 + close * close);
            Disc won = star, lost = one;
            if (ours > theirs) {
                won = one;
                lost = star;
                most = fits;
                doubt = 0.0;
            }
            star = won;
            star.calm = mix(won.calm, lost.calm, share);
            star.disc = mix(won.disc, lost.disc, share);
            doubt = max(doubt, close);
        }
        float room = min(mixed * length(wall), 0.5 * (away + next));
        wall /= max(length(wall), 1e-9);
        if (look > 0 || !much || away >= room || cutOpen()) break;
        // A dot of the gas picture right at the rim of a star holds some of both sides, and where there is gas on both that rim would
        // show in steps as large as those. So each side is taken from a little farther away from it. Within the one dot where they meet
        // they pass into each other.
        vec2 dot_ = wall * pc.texel;
        float both = min(textureLod(gasTex, uv - dot_ * (room - away), 0.0).a, textureLod(gasTex, uv + dot_ * (room + away), 0.0).a);
        if (both < 0.3) break;
        vec2 beside = uv - dot_ * smoothstep(0.3, 0.8, both) * max(room * min(away, 1.0) - away, 0.0);
        vec4 there = textureLod(gasTex, beside, 0.0);
        float deep = textureLod(depthTex, beside, 0.0).r / max(there.a, 1e-3);
        if (there.a < 0.002 || deep <= pc.from || deep > pc.to) break;  // a gap in it, or that belongs to the other side of a black hole
        g = there;
        z = deep;
        home = textureLod(homeTex, beside, 0.0).xyz / g.a;
    }
    // Where gas came from is known only as finely as there are particles. As long as that agrees with a star that is whole,
    // it is where that says. How deep one looks into the star does not matter.
    float aside = star.deep > 0.5 ? 0.0 : length(home - star.home * clamp(dot(home, star.home) / max(dot(star.home, star.home), 1e-6), 0.7, 1.1));
    float whole = star.disc * smoothstep(0.4, 0.8, star.calm) * (1.0 - smoothstep(0.10, 0.28, aside)) * (1.0 - smoothstep(0.3, 0.9, doubt));
    vec2 apart = apartIn(dFdx(star.home), dFdy(star.home));
    if (!much) {
        lay(some ? g : vec4(0.0), 0.0, z, uv);
        return;
    }

    // Where there is enough of it gas looks as if it had a surface. That of a star ends in a sharp rim, and the few particles
    // farther out are no more than a haze.
    float calm = star.calm, thick = -log(max(1.0 - g.a, 5e-4)), solid = max(smoothstep(0.8, 1.9, thick), smoothstep(0.5, 1.0, calm) * star.disc * smoothstep(0.02, 0.15, g.a));
    float thin = g.a * mix(1.0, 0.35 * g.a, calm);
    vec3 color = g.rgb / g.a;
    float hot = hotness(color);
    if (heat) color *= mix(vec3(1.0), vec3(0.8, 0.45, 0.25), calm * (1.0 - solid));
    // At the edge of stirred gas one looks into less of it, and so into cooler gas that lies higher: flames.
    vec3 flames = mix(vec3(0.85, 0.20, 0.15), vec3(1.0, 0.46, 0.17), smoothstep(0.02, 0.45, thick));
    if (heat) color *= mix(mix(flames, vec3(1.0), smoothstep(0.1, 2.6, thick)), vec3(1.0), calm);
    // Where the gas of a star passes into stirred gas, one look fades into the other. Between the two places that it may have come
    // from lies the whole star, with spots that are not there.
    vec4 swirls = vec4(0.0);
    float surface = 1.0;
    if (min(whole, solid) < 1.0) {
        // How fast home changes decides how large the swirls of stirred gas are. Told from one dot to the next it would be
        // another one in each block of 2 x 2 dots. Close by, where a particle is many dots wide, it changes by less within a few
        // dots than this picture can hold. So it is told from about as far away as half a particle.
        // At the rim of a star other gas begins, from another place: up to there at most. A dot of the gas picture right there holds
        // some of both. So one goes on from what is a little farther away from it.
        float far = max(min(0.5 * sqrt(fr.gas.y * fr.replay.z) / (z * dotAngle()), 0.05 / pc.texel.y), 4.0);
        far = min(far, max(next - mixed, 0.25));
        vec4 up_to = 1.0 / max(vec4(wall, -wall) / max(away - mixed, 0.25), 1.0 / far);
        vec2 off = wall * -max(mixed - away, 0.0), from = uv + off * pc.texel;
        vec3 there = homeBeside(from, home);
        vec3 right = changeAlong(from, vec2(pc.texel.x, 0.0), up_to.xz, there), down = changeAlong(from, vec2(0.0, pc.texel.y), up_to.yw, there);
        home = there - right * off.x - down * off.y;
        vec2 stirred = apartIn(right, down);
        float lod = log2(stirred.x);
        // Two rims right beside each other leave no room to tell it.
        swirls = swirlsAt(home, lod, stirred.y, mix(2.2, 5.0, solid) * pc.texel.y / stirred.x) * smoothstep(2.0, 4.0, (away + next) / mixed);
        surface = stirredAt(home, lod, swirls);
    }
    // It ends in tongues and torn threads. What is thin are only the brightest of those, with sparks between them, see gas_order.comp. Only
    // the fuzziness makes haze of it.
    float torn = thick * clamp(1.0 + 1.5 * swirls.g + 2.0 * swirls.b + 1.2 * swirls.a, 0.25, 2.0);
    solid = mix(solid, max(smoothstep(0.55, 1.15, torn), solid * calm), fr.spark.x * (1.0 - whole));
    thin *= mix(1.0, 1.6 * smoothstep(-0.10, 0.45, 1.0 * swirls.g + 1.4 * swirls.b + 0.8 * swirls.a), fr.spark.x * (1.0 - calm));
    float strands = strandsAt(swirls, calm, thin);
    if (solid * whole > 0.0) {
        float lod = log2(apart.x);
        vec4 now, next_;
        vec2 flows;
        boilingNow(now, next_, flows);
        surface = mix(surface, star.deep > 0.5 ? insideAt(star.home, lod, now, next_) : surfaceAt(star.home, lod, now, next_, flows), whole);
    }
    // The fuzziness lets all that melt into an even glow.
    float clear = 0.3 + 0.7 * fr.spark.x;
    surface = pow(surface, clear);
    strands = pow(strands, clear);
    // Colors that stand for something keep their hue.
    color *= heat ? mix(tinted(strands, hot, calm), tinted(surface, hot, max(whole, calm)), solid) : vec3(pow(mix(strands, surface, solid), 0.7));
    float share = mix(thin, 1.0, solid);
    lay(vec4(color * share, share), g.a, z, uv);
}

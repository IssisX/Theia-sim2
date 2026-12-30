#version 460
// The same as gas_lay.frag where each of the nine larger dots around this one has to be looked at on its own:
// - Near the rims of stars that are drawn in larger dots each of them counts by how much of this one is on the same side of a rim.
// - Before gas that is much nearer in some places around than in others each tells how much of its wide gas is before that of this dot.
#include "gas_lay.glsl"
#include "fit.glsl"
#include "disc_on_picture.glsl"

// The two depths that the gas of this dot seems to be at, and how much of it is at the farther one: along an edge a dot has some of what
// is before and some of what is behind. They have the mean, the spread and the lean of all its depths. If it is at two, they are those.
vec3 ownDepths(vec4 own) {
    float all_ = max(own.y, 1e-6), mean = own.x / all_, m = behindStar(mean), squared = own.z / all_;
    float spread2 = max(squared - m * m - 1e-3 * m * m, 0.0) + 1e-8, spread = sqrt(spread2);  // that much is only rounded
    float lean = clamp(0.5 * (own.w / all_ - 3.0 * m * squared + 2.0 * m * m * m) / (spread2 * spread), -5.0, 5.0), root = sqrt(1.0 + lean * lean);
    return vec3(mean + starFar() * spread * (lean + vec2(-root, root)), 0.5 - 0.5 * lean / root);
}
// The wide gas of one of the larger dots that is before that of this one: all that is before the nearest around, and of what lies between
// that and the farthest as much as is before such a depth. That is taken to be spread evenly over some way, a short one if it is thin.
void wideBefore(ivec2 at, vec3 own, out vec4 color, out float depth, out vec3 home) {
    vec4 where = texelFetch(where_, at, 0);
    ivec2 part = ivec2(textureSize(where_, 0).x, 0), one = at + part, two = one + part;
    color = texelFetch(wideColor, one, 0);
    depth = texelFetch(wideDepth, one, 0).r;
    home = texelFetch(wideHome, one, 0).rgb;
    if (where.y == 0.0) return;
    vec4 more = texelFetch(wideColor, two, 0) - color;
    if (more.a < 1e-3) return;
    vec2 lies = texelFetch(wideDepth, two, 0).rg / more.a;
    // Their mean and spread are not those of the way itself, as what is behind is hidden by what is before it: it lets `left` through.
    float left = clamp(1.0 - more.a / max(1.0 - color.a, 1e-3), 1e-3, 0.95), thick = -log(left), hidden = left / (1.0 - left);
    float way = sqrt(max(lies.y - lies.x * lies.x, 0.0) / (1.0 / (thick * thick) - hidden * (1.0 + hidden))) + 0.02;
    float from = lies.x - way * (1.0 / thick - hidden), to = min(from + way, 1.0);
    from = max(from, 0.0);
    vec2 share = clamp(((own.xy - where.x) / where.y - from) / max(to - from, 1e-3), 0.0, 1.0);
    // For the same reason the first half of the way adds more than the second.
    float t = (1.0 - mix(pow(left, share.x), pow(left, share.y), own.z)) / (1.0 - left);
    color += t * more;
    depth += t * more.a * (where.x + where.y * (from + 0.5 * mix(share.x, share.y, own.z) * (to - from)));
    home += t * (texelFetch(wideHome, two, 0).rgb - home);
}
// How much of the longest way through a star is left at a place on the picture, squared, and how that changes to the right and down.
vec3 leftAt(uint o, vec2 at) {
    vec3 eye = fit[o + 7u].xyz, right = fit[o + 9u].xyz, down = fit[o + 10u].xyz, ahead = fit[o + 8u].xyz + right * at.x + down * at.y;
    float to = dot(eye, ahead) / dot(ahead, ahead), rim = fit[o + 11u].x * outlineAt(o, at).x;
    vec3 off = eye - ahead * to;
    return vec3(rim * rim - dot(off, off), 2.0 * to * vec2(dot(off, right), dot(off, down))) / (rim * rim);
}
// How bright a star is, compared with the middle of its disc, where that much of the longest way through it is left, squared. `falls`:
// how far that goes for it. See gas.vert.
vec3 dimmed(float left, vec3 light, float falls) {
    float hot = clamp(1.7 * light.b / light.r - 0.6, 0.0, 1.0);
    vec3 more = mix(vec3(0.84, 0.95, 0.99), vec3(0.85), hot) * falls;
    return 1.0 - more + more * pow(vec3(clamp(left, 1e-4, 1.0)), vec3(0.5, mix(vec2(0.75, 1.25), vec2(0.5), hot)));
}
// How far what the nine larger dots show ends at the rim of a star, 0 to 1. `in_`: which of them are inside of it. The rim may be hidden behind
// other gas, or gas of that star that is stirred up goes on beyond it. Then what lies there changes across the rim no faster than beside it.
float endsAt(ivec2 first, mat3 in_) {
    vec3 across = in_[0] + in_[1] + in_[2];
    vec2 lie = vec2(across.z - across.x, dot(in_[2] - in_[0], vec3(1.0)));  // the places of those inside, added up
    float many = dot(across, vec3(1.0));
    if (many < 0.5 || many > 8.5) return 1.0;
    vec4 all_ = vec4(0.0), inside = vec4(0.0), right = vec4(0.0), down = vec4(0.0);
    for (int n = 0; n < 9; ++n) {
        ivec2 at = ivec2(n % 3, n / 3);
        vec4 home = texelFetch(wideHome, first + at, 0);
        all_ += home;
        inside += in_[at.y][at.x] * home;
        right += float(at.x - 1) * home;
        down += float(at.y - 1) * home;
    }
    // Two planes that lean alike, one through those inside and one through the others: how far they are apart, and how much they lean.
    vec4 apart = (6.0 * inside - many / 1.5 * all_ - lie.x * right - lie.y * down) / (many * (9.0 - many) / 1.5 - dot(lie, lie));
    right = (right - lie.x * apart) / 6.0;
    down = (down - lie.y * apart) / 6.0;
    return smoothstep(0.1, 0.8, sqrt(dot(apart, apart) / (dot(right, right) + dot(down, down) + 1e-5)));
}

void main() {
    vec2 at = gl_FragCoord.xy / float(WIDE_DOTS) + 1.0, f = fract(at) - 0.5, here = fromMiddle(gl_FragCoord.xy * fr.soft.zw);
    ivec2 first = ivec2(at) - 1;
    vec4 gas = ownGas();
    if (!oneByOne(at, curveAt(at))) discard;
    vec3 own = ownDepths(gas);
    vec3 x = vec3(0.5 * (0.5 - f.x) * (0.5 - f.x), 0.75 - f.x * f.x, 0.5 * (0.5 + f.x) * (0.5 + f.x));
    vec3 y = vec3(0.5 * (0.5 - f.y) * (0.5 - f.y), 0.75 - f.y * f.y, 0.5 * (0.5 + f.y) * (0.5 + f.y));
    mat3 share = outerProduct(x, y), counts = share, seen = mat3(0.0), discs;
    // Half a number more: a GPU may divide a little too low, and mod() would be off by all of what it divides by.
    for (int n = 0; n < 9; ++n) discs[n / 3][n % 3] = texelFetch(where_, first + ivec2(n % 3, n / 3), 0).z + 0.5;

    uint its = 0u;  // the star that is seen here
    float front = 1e9;
    for (uint k = 0u; k < uint(fr.space.z); ++k) {
        uint o = k * STAR_VECS;
        float one = fit[o + 11u].z;
        if (one <= 0.0) continue;
        // The gas at a rim ends as gently as that of a star that is drawn in the usual dots.
        float covered = 1.0 - exp(-exp2(clamp(1.1 * insideDisc(o, here).y - 2.6, -20.0, 5.0)));
        mat3 in_ = mat3(step(one, mod(discs[0], 2.0 * one)), step(one, mod(discs[1], 2.0 * one)), step(one, mod(discs[2], 2.0 * one)));
        float within = dot(share[0], in_[0]) + dot(share[1], in_[1]) + dot(share[2], in_[2]);
        float beside = (1.0 - covered) / max(1.0 - within, 1e-3), inside = covered / max(within, 1e-3);
        counts = matrixCompMult(counts, (in_ * (inside - beside) + beside - 1.0) * endsAt(first, in_) + 1.0);
        if (covered > 0.5 && starDepth(k) < front) {
            front = starDepth(k);
            its = k;
            seen = in_;
        }
    }
    vec4 color = vec4(0.0), star = vec4(0.0);
    vec3 home = vec3(0.0), aside = vec3(0.0);
    vec2 falls = vec2(0.0);
    float depth = 0.0, all_ = 0.0;
    for (int n = 0; n < 9; ++n) {
        ivec2 at_ = ivec2(n % 3, n / 3), from = first + at_;
        float w = counts[at_.y][at_.x] + 1e-3 * share[at_.y][at_.x], on = w * seen[at_.y][at_.x];  // where none is on the same side they all count
        vec4 whole = texelFetch(wideColor, from, 0), c = whole;
        vec2 lies = texelFetch(wideDepth, from, 0).rg;
        float d = lies.x;
        vec3 h;
        if (pc.before != 0u) wideBefore(from, own, c, d, h);
        else h = texelFetch(wideHome, from, 0).rgb;
        color += w * c;
        star += on * c;
        falls += w * vec2(lies.y, whole.a);
        depth += w * d;
        home += w * h;
        all_ += w;
        aside += on * vec3(vec2(at_) - 1.0 - f, 1.0);
    }
    // The light of that star falls off so steeply at its rim that the larger dots, which lie farther in, are too bright for this one.
    if (star.a > 1e-3) {
        vec3 left = leftAt(its * STAR_VECS, here), light = fr.starColor[its].rgb;
        float much = falls.x / max(falls.y, 1e-3), there = left.x + dot(left.yz, aside.xy / aside.z * 2.0 * float(WIDE_DOTS) * fr.soft.zw);
        color.rgb += star.rgb * (dimmed(left.x, light, much) / dimmed(there, light, much) - 1.0);
    }
    lay(color / all_, depth / all_, home / all_);
}

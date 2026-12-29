// Sunlight around the planets while they are whole: the air over them, and the shadow that one throws on the others.
// Needs world.glsl. All of it is worked out where a planet is a ball of radius 1.
const float AIR_HEIGHT = 0.022;  // over which the air thins out
const float AIR_LEVEL = 8.45;    // how much more of it lies along the ground than straight up: sqrt(pi / 2 / AIR_HEIGHT)

// Gas scatters blue first, dust all colors alike. Straight up from the ground. The air of every other planet is like Earth's.
vec3 airDepth(uint who) { return (who & 1u) == 0u ? vec3(0.014, 0.034, 0.085) : vec3(0.020, 0.019, 0.017); }
// What only swallows light: without ozone the sky would be green where day turns into night.
vec3 airDark(uint who) { return (who & 1u) == 0u ? vec3(0.010, 0.022, 0.0) : vec3(0.0, 0.004, 0.012); }
vec3 airColor(uint who) { return (who & 1u) == 0u ? vec3(0.72, 0.90, 1.0) : vec3(1.0, 0.66, 0.40); }

// Air along a way that leaves the ground at an angle with this cosine, after Schuler (2012).
float airAlong(float up) {
    float a = AIR_LEVEL / ((AIR_LEVEL - 1.0) * abs(up) + 1.0);
    if (up >= 0.0) return a;
    float across = sqrt(max(1.0 - up * up, 0.0));
    return 2.0 * AIR_LEVEL * exp(min((1.0 - across) / AIR_HEIGHT, 20.0)) * sqrt(across) - a;
}
// All the air above a place that far from the center, along a way that leaves it at that angle. `deep`: how many times
// AIR_HEIGHT below the round shape it still gets denser.
float airAbove(float r, float up, float deep) { return exp(min((1.0 - r) / AIR_HEIGHT, deep)) * airAlong(abs(up)); }
float airOf(uint who) { return fr.light.z * smoothstep(0.35, 0.85, wholeShare(who * 2u * FIT_VECS)); }
// What the air leaves of sunlight that comes in at this angle.
vec3 sunThrough(uint who, float up) { return exp(-(airDepth(who) + airDark(who)) * airOf(who) * airAlong(up)); }

// Share of the sun that a planet leaves for a point outside of it.
float shadeOf(uint o, vec3 p) {
    uint f = o * 2u * FIT_VECS;
    float there = smoothstep(0.3, 0.7, wholeShare(f)), size = fr.world[o].x;
    if (there <= 0.0) return 1.0;
    vec3 from = turnedBack(f, p - fit[f].xyz) / size, way = turnedBack(f, fr.sun.xyz) / size;
    float w = length(way), along = -dot(from, way) / w;
    if (along <= 0.0) return 1.0;
    float past = length(from + way * (along / w)), soft_ = min(0.04 + 0.05 * along, 0.4);
    return 1.0 - 0.94 * there * (1.0 - smoothstep(1.0 - soft_, 1.0 + soft_, past));
}
// And that all others leave for a point on this one.
float otherShade(uint who, vec3 p) {
    float left = 1.0;
    for (uint o = 0u; o < fr.worlds.x; ++o)
        if (o != who) left *= shadeOf(o, p);
    return left;
}

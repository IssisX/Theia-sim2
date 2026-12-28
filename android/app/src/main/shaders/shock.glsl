// The light of a shock front, needs front.glsl. How bright it is follows the third root of the energy it gives to the
// matter: a front that has crossed a planet does a thousandth of what the impact does, and still has to show.
float shockEnergy(uint shock) { return float(shock >> 8) / 12.5 - 20.0; }  // logarithm to the base 2
// Sharp ahead, and a glow that stays behind. A loose drop that was thrown out glows on like a spark.
const float SPARK = 0.25;
float shockPulse(float time, float loose) {
    float t = max(time, 0.0);
    return smoothstep(-FRONT_RISE, 0.0, time) * mix(mix(exp(-t / 0.09), exp(-t / 0.012), 0.93), exp(-t / SPARK), loose);
}
float frontLight(float time, float energy, float loose) {
    return smoothstep(-14.5, -11.0, energy) * exp2(energy / 3.0) * shockPulse(time, loose);
}
float frontLight(uint shock, float loose) {
    return shock < 256u ? 0.0 : frontLight(shownTime(shock), shockEnergy(shock), loose);
}
vec3 shockColor(float time, float energy, float loose) {
    float hot = smoothstep(-12.0, -4.0, energy), late = 1.0 - exp(-max(time, 0.0) / mix(0.03, SPARK, loose));
    return mix(mix(vec3(1.0, 0.62, 0.26), vec3(1.0, 0.92, 0.80), hot), vec3(1.0, 0.24, 0.04), late);
}
vec3 shockColor(uint shock, float loose) { return shockColor(shownTime(shock), shockEnergy(shock), loose); }

// What a ball shines with on its own.
vec3 shockGlow(Look l) {
    float loose = 1.0 - condensedShare(l.rho);
    return shockColor(l.shock, loose) * (16.0 * frontLight(l.shock, loose));
}

// Up to 8 in code units each way, in steps of 1/64.
uint packMotion(vec3 v) { uvec3 q = uvec3(clamp(v * 64.0 + 512.5, 0.0, 1023.0)); return q.x | q.y << 10 | q.z << 20; }
vec3 unpackMotion(uint m) { return (vec3(m & 1023u, (m >> 10) & 1023u, (m >> 20) & 1023u) - 512.0) / 64.0; }

// When a shock last went through a particle and how hard it hit, in 16 bits. The lower ten: time since then, finer in
// the beginning. The upper six: energy it gave to the matter, by its logarithm. 0 = no shock, or too long ago.
uint packFront(float age, float energy) {
    float s = (log2(max(energy, 1e-12)) + 15.5) * 3.75, t = sqrt(max(age, 0.0) / FRONT_REACH) * 1023.0 + 0.5;
    if (s < 0.75 || t >= 1024.0) return 0u;
    return uint(t) | uint(min(s, 62.5) + 0.5) << 10;  // what is packed again stays the same
}
float frontAge(uint f) { float t = float(f & 1023u) / 1023.0; return t * t * FRONT_REACH; }
float frontEnergy(uint f) { return exp2(float(f >> 10) / 3.75 - 15.5); }

// What the picture knows of it, eight bits each: time since the front arrived at the shown moment, finer in the
// beginning. Before FRONT_RISE it is still on its way.
const float FRONT_RISE = 0.012, FRONT_LONGEST = 0.5;
uint packShown(float time, float energy) {
    float s = (log2(max(energy, 1e-12)) + 20.0) * 12.5, t = (time + FRONT_RISE) / FRONT_LONGEST;
    if (s < 1.0 || t < 0.0 || t >= 1.0) return 0u;
    return uint(sqrt(t) * 255.0) | uint(min(s, 254.5) + 0.5) << 8;
}
float shownTime(uint f) { float t = float(f & 255u) / 255.0; return t * t * FRONT_LONGEST - FRONT_RISE; }

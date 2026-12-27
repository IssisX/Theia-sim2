// When a shock last went through a particle and how hard it hit, in 16 bits. The lower eight: time since then. The
// upper eight: energy it gave to the matter, by its logarithm. 0 = no shock, or too long ago to show.
uint packFront(float age, float energy) {
    float s = (log2(max(energy, 1e-12)) + 20.0) * 12.5;
    if (s < 1.0 || age * FRONT_UNITS > 254.5) return 0u;
    return uint(max(age, 0.0) * FRONT_UNITS + 0.5) | uint(min(s, 254.5) + 0.5) << 8;
}
float frontAge(uint f) { return float(f & 255u) / FRONT_UNITS; }
float frontEnergy(uint f) { return exp2(float(f >> 8) / 12.5 - 20.0); }

// The same as the picture knows it: time since the front arrived at the shown moment, finer in the beginning. Before
// FRONT_RISE it is still on its way.
const float FRONT_RISE = 0.012, FRONT_LONGEST = 0.5;
uint packShown(float time, float energy) {
    float s = (log2(max(energy, 1e-12)) + 20.0) * 12.5, t = (time + FRONT_RISE) / FRONT_LONGEST;
    if (s < 1.0 || t < 0.0 || t >= 1.0) return 0u;
    return uint(sqrt(t) * 255.0) | uint(min(s, 254.5) + 0.5) << 8;
}
float shownTime(uint f) { float t = float(f & 255u) / 255.0; return t * t * FRONT_LONGEST - FRONT_RISE; }

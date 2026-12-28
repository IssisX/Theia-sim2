// A planet is built round, and every particle has a place in it: its home. While a planet is whole, one map leads from
// there to where its matter is now: it turns with the planet and stretches with the tides. world_fit.comp finds it.
// What lies on the surface is known at home, so it stays with the matter wherever that goes.
#ifndef HOME_BINDING
#define HOME_BINDING 7
#define FIT_BINDING 8
#endif
layout(std430, set = 0, binding = HOME_BINDING) readonly buffer HomeBlock { uvec2 home[]; };
layout(std430, set = 0, binding = FIT_BINDING) readonly buffer FitBlock { vec4 fit[]; };

vec3 homeOf(uvec2 w) { return vec3(unpackSnorm2x16(w.x), unpackSnorm2x16(w.y & 0xFFFFu).x) * HOME_REACH; }
float homeHeat(uvec2 w) { return float(w.y >> 16) / 65535.0 * RAMP_MAX_KELVIN; }  // Kelvin

// Where iron meets rock and in the very middle the density of a particle is off, and its temperature with it, from the
// first moment on. How much is missing there, and the temperature that belongs there.
float missingHeat(uint material, uvec2 w, float deep, out float usual) {  // `deep`: 0 in the middle of the layer, 1 at its edge
    float x = deep * deep;
    usual = max(dot(fr.homeHeat[material].xyz, vec3(1.0, x, x * x)), 1.0);
    return usual - homeHeat(w);
}

// Which of the maps: rock and iron of Earth, then of Theia.
uint fitOf(uint material) { return ((material >> 1) * 2u + (material & 1u)) * FIT_VECS; }
float wholeShare(uint f) { return fit[f].w; }  // of the matter that the map is for
vec3 turnedBy(uint f, vec3 v) { return vec3(dot(fit[f + 1u].xyz, v), dot(fit[f + 2u].xyz, v), dot(fit[f + 3u].xyz, v)); }
vec3 turnedBack(uint f, vec3 v) { return vec3(dot(fit[f + 4u].xyz, v), dot(fit[f + 5u].xyz, v), dot(fit[f + 6u].xyz, v)); }
// A direction square to a surface goes another way than one along it.
vec3 squareTo(uint f, vec3 n) { return n.x * fit[f + 4u].xyz + n.y * fit[f + 5u].xyz + n.z * fit[f + 6u].xyz; }

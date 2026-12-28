// Rock and iron as measured: forsterite and an iron alloy with a little silicon, each a table over density and energy
// (core/rock.h says where it comes from). It knows what the formula in eos.h can only sketch: the pressure of vapor,
// the heat that melting and boiling take, and how much of a mix is vapor.
//
// Compiled twice like eos.h, same units.
#ifndef THEIA_SHARED_ROCK_H
#define THEIA_SHARED_ROCK_H

#include "eos.h"

// One row per density: three to a factor of two up to ROCK_DENSE, 32 beyond. One column per energy above the row's
// lowest one, evenly spaced in log2(1 + energy / ROCK_ENERGY).
// Per material the rows' own values come first, see RockRow, then the cells: pressure / density, kelvin, speed of
// sound, share of vapor.
#define ROCK_ROWS 199
#define ROCK_COLUMNS 136
#define ROCK_THIN_ROWS 51.0f
#define ROCK_THIN_STEPS 3.0f
#define ROCK_DENSE_STEPS 32.0f
#define ROCK_DENSE 0.044339258778752215f  // 1024 kg/m^3
#define ROCK_ENERGY 0.007991670006012298f  // 500 kJ/kg
#define ROCK_ENERGY_STEPS 12.0f
#define ROCK_CELLS (ROCK_ROWS * (1 + ROCK_COLUMNS))  // vec4s per material

#ifdef __cplusplus
#include "core/math.h"
namespace theia {
using std::exp2;
using std::log2;
const Vec4f* rockTable();
inline Vec4f mix(const Vec4f& a, const Vec4f& b, float t) {
    return {mix(a.x, b.x, t), mix(a.y, b.y, t), mix(a.z, b.z, t), mix(a.w, b.w, t)};
}
#define ROCK(i) rockTable()[i]
#define ROCK_VEC4 Vec4f
#else
#define ROCK(i) rock[i]
#define ROCK_VEC4 vec4
#endif

struct RockRow {
    int row;
    float next;            // share of the row after it
    float least;           // energy at the lowest temperature that the solver allows
    float melting, molten;  // energies where melting starts and ends
    float critical;        // kelvin; hotter than that, liquid and vapor are the same
};

struct RockState {
    float pressure, soundSpeed, tempK;
    float vapor;           // share of the mass; above the critical temperature 1 is thin and 0 is dense
    float perK;            // energy that one more kelvin takes at this density, latent heat included
};

EOS_FN RockRow rockRow(uint material, float rho) {
    float octaves = log2(rho / ROCK_DENSE);
    float at = max(ROCK_THIN_ROWS + octaves * (octaves < 0.0f ? ROCK_THIN_STEPS : ROCK_DENSE_STEPS), 0.0f);
    RockRow r;
    r.row = min(int(at), ROCK_ROWS - 2);
    r.next = at - float(r.row);
    int i = int(material) * ROCK_CELLS + r.row;
    ROCK_VEC4 v = mix(ROCK(i), ROCK(i + 1), r.next);
    r.least = v.x;
    r.melting = v.y;
    r.molten = v.z;
    r.critical = v.w;
    return r;
}

EOS_FN RockState rockState(uint material, RockRow r, float rho, float u) {
    float at = log2(1.0f + max(u - r.least, 0.0f) / ROCK_ENERGY) * ROCK_ENERGY_STEPS;
    int column = min(int(at), ROCK_COLUMNS - 2);
    int i = int(material) * ROCK_CELLS + ROCK_ROWS + r.row * ROCK_COLUMNS + column;
    ROCK_VEC4 a = mix(ROCK(i), ROCK(i + ROCK_COLUMNS), r.next);
    ROCK_VEC4 b = mix(ROCK(i + 1), ROCK(i + ROCK_COLUMNS + 1), r.next);
    ROCK_VEC4 v = mix(a, b, at - float(column));
    float wide = ROCK_ENERGY * exp2(float(column) / ROCK_ENERGY_STEPS) * (exp2(1.0f / ROCK_ENERGY_STEPS) - 1.0f);
    RockState s;
    s.pressure = max(v.x, 0.0f) * rho;
    s.tempK = v.y;
    s.soundSpeed = v.z;
    s.vapor = v.w;
    s.perK = wide / max(b.y - a.y, 1e-3f);
    return s;
}

// Share of the mass that is no longer solid.
EOS_FN float rockMelted(RockRow r, float u) {
    return clamp((u - r.melting) / (r.molten - r.melting), 0.0f, 1.0f);
}

EOS_FN uint rockPhase(RockRow r, RockState s, float u) {
    if (s.tempK > r.critical) return s.vapor > 0.5f ? PHASE_VAPOR : PHASE_SUPERCRITICAL;
    if (s.vapor > 0.99f) return PHASE_VAPOR;
    if (s.vapor > 0.01f) return PHASE_MIXED;
    return rockMelted(r, u) >= 0.5f ? PHASE_MELT : PHASE_SOLID;
}

#ifdef __cplusplus
}  // namespace theia
#endif
#endif

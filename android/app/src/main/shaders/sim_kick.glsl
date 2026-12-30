// Second half-kick and radiative cooling of exposed matter. The last step of a cycle (pc.a = 1)
// also applies the rest of the gravity kick, over the time the cycle really took.
#include "sim_common.glsl"
#include "holes.glsl"
#ifdef STAR_GAS
#include "gas.h"
#endif
layout(local_size_x = 64) in;

void main() {
    uint i = gl_GlobalInvocationID.x;
    if (i >= cfg.n || pos[i].w == 0.0) return;
    float dt = st.dt;
    vec4 v = vel[i] + 0.5 * dt * acc[i];
    if (pc.a == 1u) v.xyz += (st.cycleTime + dt - st.openKick) * grav[i].xyz;
    if (holesAct()) {
        // The heat in acc went by the speed that was foreseen, so it is too much by the square of what that was off. In a
        // crash of planets that is next to nothing. But what crashes right before a hole changes its speed a lot in a step.
        vec3 off = v.xyz - pred[i].xyz;
        v.w -= dot(off, off);
        float quick = 0.0;
        holesPull(pos[i].xyz, 0.0, 0.0, quick);
        for (uint k = 0u; k < cfg.holes; ++k) quick = max(quick, haste(k, pos[i].xyz, v.xyz, pred[i].w));
        uint limit = floatBitsToUint(clamp(HOLE_PACE / sqrt(max(quick, 1e-12)), 1e-7, 1.0));
        if (limit < st.dtCandidate) atomicMin(st.dtCandidate, limit);
    }
    v.xyz *= st.velocityKeep;

    uint mat = meta[i].y & 1u;
    float rho = thermo[i].x;
#if defined(GALAXIES)
    // Whatever heat it got beyond what it keeps has left it as light, see galaxy.h. Stars and dark matter have none.
    float keeps = i < cfg.listed ? galaxyEnergy(rho) : 0.0;
    ledger[i] += v.w - keeps;
    v.w = keeps;
    vel[i] = v;
    // Those that circle in the middle of a galaxy take the least time for that.
    if (pc.a == 1u) {
        float soft = i >= cfg.starsEnd ? cfg.darkEps2 : cfg.eps2;
        uint limit = floatBitsToUint(clamp(GALAXY_PACE / cfg.substeps * sqrt(sqrt(soft) / max(length(grav[i].xyz), 1e-12)), 1e-7, 1.0));
        if (limit < st.dtCandidate) atomicMin(st.dtCandidate, limit);
    }
#elif defined(STAR_GAS)
    // It loses no heat: light takes far longer to get out of that much gas than any of this lasts.
    float added = max(gasEnergy(rho, GAS_COLDEST) - v.w, 0.0);
    v.w += added;
    vel[i] = v;
    ledger[i] -= added;
#else
#ifdef MEASURED_ROCK
    RockRow row = rockRow(mat, rho);
    float floorU = row.least;
#else
    Material m = cfg.mat[mat];
    float uCold = coldEnergy(mat, rho);
    float floorU = uCold + m.cv * cfg.minK;
#endif
    float added = max(floorU - v.w, 0.0);
    v.w += added;

    // Graybody cooling through the exposed fraction of the particle's surface. dT/dt = -k T^4
    // has the closed form T / y with y^3 = 1 + 3 k dt T^3, so any boost factor stays stable.
    float radiated = 0.0;
    float h = pred[i].w;
    float exposed = smoothstep(0.12, 0.45, surf[i].w);
    exposed = max(exposed, smoothstep(0.25, 0.9, h));
#ifdef MEASURED_ROCK
    RockState s = rockState(mat, row, rho, v.w);
    // Rock that is hotter than this wraps itself in its own vapor, and what shines is the top of those clouds, where
    // the vapor turns into droplets again (Thompson & Stevenson 1988; Lock et al. 2018).
    float tempK = min(s.tempK, 2300.0), perK = s.perK, heat = perK * tempK;
#else
    float tempK = temperatureK(m, rho, v.w - uCold), perK = m.cv, heat = v.w - uCold;
#endif
    if (st.velocityKeep == 1.0 && cfg.coolingK > 0.0 && exposed > 0.0 && tempK > cfg.spaceK) {
        float k = cfg.coolingK * exposed * h * h / pos[i].w / perK;
        float x = 3.0 * k * dt * tempK * tempK * tempK, y = pow(1.0 + x, 1.0 / 3.0);
        // 1 - 1 / y, but not as the difference of two nearly equal numbers: slow cooling would drown in their rounding.
        float share = min(x / (y * (y * y + y + 1.0)), 1.0 - cfg.spaceK / tempK);
        radiated = max(min(heat * share, v.w - floorU), 0.0);
        v.w -= radiated;
    }
    vel[i] = v;
    ledger[i] += radiated - added;
#endif
}

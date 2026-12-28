// Second half-kick and radiative cooling of exposed matter. The last step of a cycle (pc.a = 1)
// also applies the rest of the gravity kick, over the time the cycle really took.
#include "sim_common.glsl"
layout(local_size_x = 64) in;

void main() {
    uint i = gl_GlobalInvocationID.x;
    if (i >= cfg.n) return;
    float dt = st.dt;
    vec4 v = vel[i] + 0.5 * dt * acc[i];
    if (pc.a == 1u) v.xyz += (st.cycleTime + dt - st.openKick) * grav[i].xyz;
    v.xyz *= st.velocityKeep;

    uint mat = meta[i].y & 1u;
    float rho = thermo[i].x;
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
}

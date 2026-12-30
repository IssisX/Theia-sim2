// Hierarchical sums (64 values per invocation and level) keep float rounding near 1e-6.
#include "sim_common.glsl"
#include "sim_squeeze.glsl"
#include "holes.glsl"
layout(local_size_x = 64) in;

void main() {
    uint g = gl_GlobalInvocationID.x;
    vec4 e = vec4(0.0), l = vec4(0.0), p = vec4(0.0), s = vec4(0.0), x = vec4(0.0), w = vec4(0.0);
    if (pc.first == 0u) {
        uint begin = g * 64u;
        if (begin >= cfg.n) return;
        for (uint i = begin; i < min(begin + 64u, cfg.n); ++i) {
            vec4 q = pos[i];
            vec4 v = vel[i];
            float m = q.w, none = 0.0;
            if (m == 0.0) continue;
#if defined(GALAXIES)
            const float front = 0.0;  // there is no rock that would ring
#else
            float front = m * frontPower(i);
#endif
            float heat = m * max(aux[i].w, 0.0);
            e += m * vec4(0.5 * dot(v.xyz, v.xyz), v.w, 0.5 * grav[i].w, ledger[i]);
            if (holesAct()) e.z += m * holesPull(q.xyz, 0.0, 0.0, none).w;
            l += vec4(m * cross(q.xyz, v.xyz), heat);
            p.xyz += m * v.xyz;
            p.w = max(p.w, aux[i].y);
            s.xyz += heat * q.xyz;
            s.w = max(s.w, thermo[i].x);
            x.x = max(x.x, length(v.xyz));
#if defined(MEASURED_ROCK)
            uint mat = meta[i].y & 1u;
            RockRow row = rockRow(mat, thermo[i].x);
            float vapor = rockState(mat, row, thermo[i].x, v.w).vapor;
            x.y += m * vapor;
            x.z += m * max(rockMelted(row, v.w) - vapor, 0.0);
#elif defined(GALAXIES)
            if (i < cfg.listed) x.y += m * galaxyBirths(thermo[i].x);
#elif !defined(STAR_GAS)
            uint phase = (meta[i].y >> 8) & 0xFFu;
            x.y += phase >= PHASE_VAPOR && thermo[i].x < cfg.mat[meta[i].y & 1u].rho0 ? m : 0.0;
            x.z += phase == PHASE_MELT || phase == PHASE_MIXED ? m : 0.0;
#endif
            w += front * vec4(q.xyz, 1.0);
        }
    } else {
        uint stride = pc.a;  // partial sums available from the previous level
        uint begin = g * 64u;
        if (begin >= stride) return;
        for (uint k = begin; k < min(begin + 64u, stride); ++k) {
            uint o = pc.b + k * 6u;
            e += scratch[o];
            l += scratch[o + 1u];
            vec4 pp = scratch[o + 2u], ss = scratch[o + 3u], xx = scratch[o + 4u];
            p = vec4(p.xyz + pp.xyz, max(p.w, pp.w));
            s = vec4(s.xyz + ss.xyz, max(s.w, ss.w));
            x = vec4(max(x.x, xx.x), x.yzw + xx.yzw);
            w += scratch[o + 5u];
        }
    }
    uint o = pc.count + g * 6u;
    scratch[o] = e;
    scratch[o + 1u] = l;
    scratch[o + 2u] = p;
    scratch[o + 3u] = s;
    scratch[o + 4u] = x;
    scratch[o + 5u] = w;
}

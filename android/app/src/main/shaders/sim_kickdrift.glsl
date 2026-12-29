// First half-kick and drift (kick-drift-kick leapfrog), plus full-step predictions for the force
// pass. The first step of a cycle (pc.a = 1) also applies gravity for the first half of the cycle.
#include "sim_common.glsl"
layout(local_size_x = 64) in;
#ifdef HOLES  // a program of its own: what a group shares takes room on the phone, so fewer groups can run at a time
layout(std430, set = 1, binding = 0) buffer FellBlock { uint gone; vec4 fell[]; };  // see sim_holes
shared vec3 pulled[64 * MAX_POINTS];
#define FROM_HOLE(k) pulled[gl_LocalInvocationIndex * MAX_POINTS + (k)]
#include "holes.glsl"
#endif

void moveOn(uint i) {
    float dt = st.dt;
    bool opens = pc.a == 1u;
    vec4 a = acc[i];
    vec4 v = vel[i] + 0.5 * dt * a;
    if (opens) v.xyz += st.openKick * grav[i].xyz;
    v.w = max(v.w, 0.0);
    if (opens) ledger[i] = 0.0;
    vec3 at = pos[i].xyz;
#ifdef HOLES
    fall(at, v.xyz, dt);
    if (swallowed(at, dt)) {
        // Gone, before it and its neighbors push each other again: all pushes so far both sides had. What it has goes to the
        // hole at the end of the step, see sim_holes: place, speed and heat, less what that is still too much, see sim_kick.
        vec3 push = 0.5 * dt * a.xyz;
        pos[i] = vec4(1e6, 1e6, 1e6, 0.0);
        vel[i] = vec4(v.xyz, v.w - dot(push, push));
        pred[i].xyz = at;
        aux[i].w = ON_ITS_WAY;
        atomicAdd(gone, 1u);
        return;
    }
#else
    at += dt * v.xyz;
#endif
    pos[i].xyz = at;
    vel[i] = v;

    float h = pred[i].w * clamp(1.0 + dt * aux[i].z / 3.0, 0.85, 1.15);
    pred[i] = vec4(v.xyz + 0.5 * dt * a.xyz, clamp(h, cfg.hFloor, cfg.hMax));
    aux[i].x = max(v.w + 0.5 * dt * a.w, 0.0);
}

void main() {
    uint i = gl_GlobalInvocationID.x;
#ifdef HOLES
    bool act = holesAct();
    if (act)
        for (uint k = 0u; k < cfg.holes; ++k) FROM_HOLE(k) = vec3(0.0);
#endif
    if (i < cfg.n && pos[i].w > 0.0) moveOn(i);
#ifdef HOLES
    if (!act) return;
    barrier();
    uint k = gl_LocalInvocationIndex;
    if (k >= cfg.holes) return;
    vec3 sum = vec3(0.0);
    for (uint other = 0u; other < 64u; ++other) sum += pulled[other * MAX_POINTS + k];
    fell[gl_WorkGroupID.x * MAX_POINTS + k] = vec4(cfg.particleMass * sum, 0.0);
#endif
}

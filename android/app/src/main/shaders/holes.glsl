// What black holes do to matter, see shared/hole.h. They act from launch on: until then all bodies only settle.
#include "hole.h"

// In aux.w of a particle that has been swallowed in this step and is not part of the hole yet.
#define ON_ITS_WAY -1.0

bool holesAct() { return cfg.holes > 0u && st.velocityKeep == 1.0; }

float holeMass(uint k) { return st.hole[k].mass + st.hole[k].swallowed; }

// Where a hole is `ahead` of the moment that the solver has reached.
vec3 holeAt(uint k, float ahead) {
    return vec3(st.hole[k].x, st.hole[k].y, st.hole[k].z) +
           ahead * (vec3(st.hole[k].vx, st.hole[k].vy, st.hole[k].vz) + 0.5 * ahead * vec3(st.hole[k].ax, st.hole[k].ay, st.hole[k].az));
}

// The pull of a hole, per mass, at `from` as seen from the hole, and in w the potential. Nobody stays nearer than its
// reach for more than one step. Half as near the pull stops to grow and fades, so it never throws anyone. `quick`
// becomes at least the inverse square of the time that the pull takes to turn matter around.
vec4 holePull(uint k, vec3 from, inout float quick) {
    float away = length(from), r = max(away, 0.5 * st.hole[k].reach), x = st.hole[k].horizon / r;
    float m = holeMass(k), pull = m * holeGrip(x) / (r * r * r);
    quick = max(quick, pull);
    return vec4(-pull * from, m * holeDepth(x) / r - 0.5 * pull * (r - away) * (r + away));
}

// How quickly matter flies past a hole, as an inverse square like `quick`. That is no more than the pull for all that the hole
// holds and what fell in from far away. But what is faster would be through it and out again before a step is over. A hole
// that is lost in the width of a single particle, `wide`, needs no shorter steps for being smaller still.
float haste(uint k, vec3 at, vec3 v, float wide) {
    vec3 from = at - holeAt(k, 0.0), past = v - vec3(st.hole[k].vx, st.hole[k].vy, st.hole[k].vz);
    float r = max(length(from), max(0.5 * st.hole[k].reach, wide));
    return st.hole[k].horizon > 0.0 ? 0.5 * dot(past, past) / (r * r) : 0.0;
}

// All of them together. A shader that wants to know what came from each defines FROM_HOLE, where `time` times that is added up.
vec4 holesPull(vec3 at, float ahead, float time, inout float quick) {
    vec4 sum = vec4(0.0);
    for (uint k = 0u; k < cfg.holes; ++k) {
        vec4 pull = holePull(k, at - holeAt(k, ahead), quick);
#ifdef FROM_HOLE
        FROM_HOLE(k) += time * pull.xyz;
#endif
        sum += pull;
    }
    return sum;
}

// Matter falls past the holes for a while, or back for a negative one, in as many steps as its own way needs. So those
// few that are close to a hole keep their energy without holding up all others. In each step the pull is felt at the
// beginning, in the middle and at the end, and in the middle a little farther along itself: that makes the error of a
// step as small as the fourth power of its length (Chin 1997). What is swallowed never gets to the way out, where the
// error of a simpler step would cancel. FROM_HOLE gets what each hole gave beyond half of its pull at either end: holes move
// in such simple steps, so that is what they still have to get back, see sim_kickdrift.
void fall(inout vec3 at, inout vec3 v, float time) {
    if (!holesAct()) {
        at += time * v;
        return;
    }
    float quick = 0.0;
    vec3 pull = holesPull(at, 0.0, 1.0, quick).xyz;
    float steps = clamp(ceil(abs(time) * sqrt(quick) / HOLE_FINE), 1.0, HOLE_FALLS), dt = time / steps;
#ifdef FROM_HOLE
    for (uint k = 0u; k < cfg.holes; ++k) FROM_HOLE(k) *= dt / 6.0 - 0.5 * time;
#endif
    for (float k = 1.0; k <= steps; ++k) {
        v += dt / 6.0 * pull;
        at += 0.5 * dt * v;
        pull = holesPull(at, (k - 0.5) * dt, 0.0, quick).xyz;
        v += dt / 1.5 * holesPull(at + dt * dt / 24.0 * pull, (k - 0.5) * dt, dt / 1.5, quick).xyz;
        at += 0.5 * dt * v;
        pull = holesPull(at, k * dt, k < steps ? dt / 3.0 : dt / 6.0 - 0.5 * time, quick).xyz;
        v += dt / 6.0 * pull;
    }
}

// Whether a hole takes in what is at `at`, `ahead` of the moment that the solver has reached.
bool swallowed(vec3 at, float ahead) {
    if (!holesAct()) return false;
    for (uint k = 0u; k < cfg.holes; ++k)
        if (st.hole[k].horizon > 0.0 && distance(at, holeAt(k, ahead)) < st.hole[k].reach) return true;
    return false;
}

// Where a particle was when the tree was made, unless that was just now. What is near it has come along since, so that is
// where the tree has it, however fast they all fly.
vec3 placeInTree(uint i, bool justNow) {
    vec3 at = pos[i].xyz, v = vel[i].xyz;
    if (!justNow) fall(at, v, -(st.cycleTime + st.dt));
    return at;
}

// So near two holes are one: nothing goes around them any more. Half as near the pull of any two heavy points fades.
float holeTouch(uint k, uint other) {
    return max(max(st.hole[k].reach, st.hole[other].reach), HOLE_NEAR * (st.hole[k].horizon + st.hole[other].horizon));
}

// Two holes pull each other as one does whose horizon is as wide as both together: that is the same from either side.
vec4 holePair(uint k, uint other) {
    vec3 from = holeAt(k, 0.0) - holeAt(other, 0.0);
    float away = length(from), r = max(away, 0.5 * holeTouch(k, other)), x = (st.hole[k].horizon + st.hole[other].horizon) / r;
    float pull = holeGrip(x) / (r * r * r);
    return vec4(-pull * from, holeDepth(x) / r - 0.5 * pull * (r - away) * (r + away));
}

#ifndef DRIFT_GLSL
#define DRIFT_GLSL
// How a particle on a sea of lava moves, to 30 m/s.
const uint SEA_ABOVE = 1u << 30;  // it is gas or a drop, and no part of the surface
uint packDrift(vec3 v) { uvec3 q = uvec3(clamp(v * 256.0 + 512.5, 0.0, 1023.0)); return q.x | q.y << 10 | q.z << 20; }
vec3 unpackDrift(uint m) { return (vec3(m & 1023u, (m >> 10) & 1023u, (m >> 20) & 1023u) - 512.0) / 256.0; }
#endif

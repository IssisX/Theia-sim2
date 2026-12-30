// Writes particles of star gas from either source. For those of planets see publish_common.glsl. Instead of the crust the top byte of
// attr.z holds how much of the gas is still calm.
#include "particle.glsl"
#include "gas.h"
layout(std430, set = 0, binding = 1) buffer OutBlock { RenderParticle outp[]; };
layout(std430, set = 0, binding = 10) readonly buffer HomeBlock { uvec2 home[]; };

// The light from inside a blob of gas gets out only after countless detours. Of all its heat an eye outside sees this
// much: at the edge of the Sun, where gas has a million kelvin at the depth of one particle, some 6,000.
float seenHeat(float tempK, float rho, float h) { return tempK * pow(0.75 * fr.gas.x * rho * h + 0.5, -0.25); }

// Whether gas is still what it was at first, 1 to 0. No matter how it is squeezed or drawn out, it keeps its entropy. A shock raises
// that by one or more, and it stays so: such gas is calm no more, even if it cools down or comes back to its place.
float unshocked(uint i, float rho, float tempK) {
    float first = HOME_ENTROPY_FROM + HOME_ENTROPY / 65535.0 * float(home[i].y >> 16);
    return 1.0 - smoothstep(0.2, 0.6, gasEntropy(rho, 1e-6 * tempK) - first);
}

// What a byte goes on to that has held `was`. It never stops short of `now` and never goes past it.
float onTo(float was, float now, float share) {
    float next = mix(was, now, share);
    return now > was ? min(ceil(next), now) : max(floor(next), now);
}

// `rho` 0: a black hole has swallowed it. `fresh`: share of the new values to show, the rest stays what the previous frame
// showed.
void publishGas(uint i, vec3 p, float h, vec3 v, float rho, float tempK, uint mat, uint clump, vec3 normal, float surface,
                float fresh) {
    bool gone = rho <= 0.0;
    if (gone) p = fr.camPos.xyz - fr.camForward.xyz;  // behind the eye
    vec3 d = p - fr.planet.xyz, dv = v - fr.planetVel.xyz;
    float r = length(d);
    bool escaping = r > 1.3 * fr.planet.w && dot(d, dv) > 0.0 && 0.5 * dot(dv, dv) > fr.planetVel.w / max(r, 1e-3);
    vec2 a = vec2(gone ? 0.0 : seenHeat(tempK, rho, h) * 1e-3, length(v));
    float rim = clamp(surface, 0.0, 1.0) * 255.0, calm = 0.0;
    if (!gone) calm = floor(unshocked(i, rho, tempK) * 255.0 + 0.5);
    if (fresh < 1.0 && !gone) {
        RenderParticle old = outp[i];
        h = mix(old.posH.w, h, fresh);
        a = mix(unpackHalf2x16(old.attr.x), a, fresh);
        rim = onTo(float((old.attr.z >> 16) & 255u), rim, fresh);
        calm = onTo(float(old.attr.z >> 24), calm, fresh);
        normal = mix(octDecodeN(unpackSnorm2x16(old.attr.w)), normal / max(length(normal), 1e-6), fresh);
    }
    outp[i].posH = vec4(p, h);
    outp[i].attr = uvec4(packHalf2x16(a), packWay(v) | (gone ? GONE : 0u), mat | (clump << 8) | (escaping ? 1u << 13 : 0u) | (uint(rim) << 16) | (uint(calm) << 24),
                         packSnorm2x16(octEncodeN(normal)));
}

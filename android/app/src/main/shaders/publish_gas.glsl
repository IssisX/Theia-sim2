// Writes particles of star gas and their depth keys from either source. For those of planets see publish_common.glsl.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) buffer OutBlock { RenderParticle outp[]; };
layout(std430, set = 0, binding = 2) writeonly buffer KeyBlock { uint depthKey[]; };
layout(std430, set = 0, binding = 3) writeonly buffer IndexBlock { uint depthIndex[]; };

// The light from inside a blob of gas gets out only after countless detours. Of all its heat an eye outside sees this
// much: at the edge of the Sun, where gas has a million kelvin at the depth of one particle, some 6,000.
float seenHeat(float tempK, float rho, float h) { return tempK * pow(0.75 * fr.gas.x * rho * h + 0.5, -0.25); }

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
    float rim = clamp(surface, 0.0, 1.0) * 255.0;
    if (fresh < 1.0 && !gone) {
        RenderParticle old = outp[i];
        h = mix(old.posH.w, h, fresh);
        a = mix(unpackHalf2x16(old.attr.x), a, fresh);
        float was = float((old.attr.z >> 16) & 255u);
        rim = rim > was ? ceil(mix(was, rim, fresh)) : floor(mix(was, rim, fresh));  // never stops short of it
        normal = mix(octDecodeN(unpackSnorm2x16(old.attr.w)), normal / max(length(normal), 1e-6), fresh);
    }
    outp[i].posH = vec4(p, h);
    outp[i].attr = uvec4(packHalf2x16(a), gone ? 1u : 0u, mat | (clump << 8) | (escaping ? 1u << 13 : 0u) | (uint(rim) << 16) | (128u << 24),
                         packSnorm2x16(octEncodeN(normal)));
    float z = dot(p - fr.camPos.xyz, fr.camForward.xyz);
    float k = clamp(log(max(z, fr.range.x) / fr.range.x) * fr.range.z, 0.0, 1.0);
    depthKey[i] = uint((1.0 - k) * 262143.0);  // ascending sort = back to front
    depthIndex[i] = i;
}

// Writes renderer particles and their depth keys from either source.
#include "particle.glsl"
layout(std430, set = 0, binding = 1) buffer OutBlock { RenderParticle outp[]; };
layout(std430, set = 0, binding = 2) writeonly buffer KeyBlock { uint depthKey[]; };
layout(std430, set = 0, binding = 3) writeonly buffer IndexBlock { uint depthIndex[]; };

// Draw lists of the hard balls: [0, n) rock, [n, 2n) iron when the core is a layer of its own.
layout(std430, set = 0, binding = 4) writeonly buffer VisibleBlock { uint visible[]; };
layout(std430, set = 0, binding = 5) buffer DrawBlock { uint drawArgs[]; };  // two indexed indirect commands

// Neighboring ids sit side by side in a planet, so they need a well-mixed hash.
uint hashId(uint x) {
    x = (x ^ (x >> 16)) * 0x7FEB352Du;
    x = (x ^ (x >> 15)) * 0x846CA68Bu;
    return x ^ (x >> 16);
}

// Queues a ball unless nothing of it can show: outside the picture, or deep inside a body.
void listBall(uint i, vec3 rel, float z, float rho, float surface, vec3 normal, bool iron) {
    float r = ballRadius(rho, iron);
    if (z - r < fr.range.x) return;
    float above = cutOpen() ? aboveCut(rel + fr.camPos.xyz) : -1e6;
    if (above > 0.0) return;
    vec2 half_ = vec2(fr.camRight.w, 1.0) / fr.camPos.w;  // tangent of the half angles
    vec2 at = vec2(dot(rel, fr.camRight.xyz), -dot(rel, fr.camUp.xyz)) + vec2(fr.camUp.w, fr.camForward.w) * half_ * z;
    if (any(greaterThan(abs(at), half_ * z + 1.5 * r))) return;
    // Iron only knows the way out of its core, so a lone drop in the rock looks buried. But no drop is as dense as a
    // core. What the cut lays bare stays, down to where the first few layers of balls hide the rest.
    if ((iron ? rho > 0.345 : condensedShare(rho) > 0.5) && above < -5.0 * r) {
        if (surface < 0.05) return;
        if (surface > 0.15 && dot(normal, rel) > 0.7 * length(normal) * length(rel)) return;  // far side
    }
    uint layer = iron && fr.quality.w > 0.0 ? 1u : 0u;
    visible[layer * fr.mode.z + atomicAdd(drawArgs[layer * 5u], 6u) / 6u] = i;
}

// `fresh`: share of the new values to show, the rest stays what the previous frame showed.
void publish(uint i, vec3 p, float h, vec3 v, float rho, float tempK, float heating, uint mat, uint phase, uint clump,
             vec3 normal, float surface, float fresh) {
    // Flag matter that is leaving Earth for good.
    vec3 d = p - fr.planet.xyz;
    vec3 dv = v - fr.planetVel.xyz;
    float r = length(d);
    bool escaping = r > 1.3 * fr.planet.w && 0.5 * dot(dv, dv) > fr.planetVel.w / max(r, 1e-3);
    vec2 a = vec2(tempK * 1e-3, length(v)), b = vec2(rho, heating);
    float rim = clamp(surface, 0.0, 1.0) * 255.0;
    if (fresh < 1.0) {
        RenderParticle old = outp[i];
        h = mix(old.posH.w, h, fresh);
        a = mix(unpackHalf2x16(old.attr.x), a, fresh);
        b = mix(unpackHalf2x16(old.attr.y), b, fresh);
        float was = float((old.attr.z >> 16) & 255u);
        rim = rim > was ? ceil(mix(was, rim, fresh)) : floor(mix(was, rim, fresh));  // never stops short of it
        normal = mix(octDecodeN(unpackSnorm2x16(old.attr.w)), normal / max(length(normal), 1e-6), fresh);
    }
    outp[i].posH = vec4(p, h);
    outp[i].attr = uvec4(packHalf2x16(a), packHalf2x16(b),
                         mat | (phase << 4) | (clump << 8) | (escaping ? 1u << 13 : 0u) | (uint(rim) << 16) |
                             (hashId(i) & 0xFF000000u),
                         packSnorm2x16(octEncodeN(normal)));
    vec3 rel = p - fr.camPos.xyz;
    float z = dot(rel, fr.camForward.xyz);
    if (fr.quality.y < 1.0) listBall(i, rel, z, b.x, rim / 255.0, normal, (mat & 1u) != 0u);
    if (fr.quality.y > 0.0) {
        float k = clamp(log(max(z, fr.range.x) / fr.range.x) * fr.range.z, 0.0, 1.0);
        depthKey[i] = uint((1.0 - k) * 262143.0);  // ascending sort = back to front
        depthIndex[i] = i;
    }
}

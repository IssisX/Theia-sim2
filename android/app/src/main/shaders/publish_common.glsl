// Writes renderer particles and their depth keys from either source.
#include "render_common.glsl"
layout(std430, set = 0, binding = 1) buffer OutBlock { RenderParticle outp[]; };
layout(std430, set = 0, binding = 2) writeonly buffer KeyBlock { uint depthKey[]; };
layout(std430, set = 0, binding = 3) writeonly buffer IndexBlock { uint depthIndex[]; };

vec2 octEncodeN(vec3 n) {
    float s = abs(n.x) + abs(n.y) + abs(n.z);
    if (s < 1e-9) return vec2(0.0);
    n /= s;
    return n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
}

vec3 octDecodeN(vec2 e) {
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}

// Neighboring ids sit side by side in a planet, so they need a well-mixed hash.
uint hashId(uint x) {
    x = (x ^ (x >> 16)) * 0x7FEB352Du;
    x = (x ^ (x >> 15)) * 0x846CA68Bu;
    return x ^ (x >> 16);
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
    float z = dot(p - fr.camPos.xyz, fr.camForward.xyz);
    float k = clamp(log(max(z, fr.range.x) / fr.range.x) * fr.range.z, 0.0, 1.0);
    depthKey[i] = uint((1.0 - k) * 262143.0);  // ascending sort = back to front
    depthIndex[i] = i;
}

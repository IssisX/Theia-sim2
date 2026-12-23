// Writes renderer particles and their depth keys from either source.
#include "render_common.glsl"
layout(std430, set = 0, binding = 1) writeonly buffer OutBlock { RenderParticle outp[]; };
layout(std430, set = 0, binding = 2) writeonly buffer KeyBlock { uint depthKey[]; };
layout(std430, set = 0, binding = 3) writeonly buffer IndexBlock { uint depthIndex[]; };

vec2 octEncodeN(vec3 n) {
    float s = abs(n.x) + abs(n.y) + abs(n.z);
    if (s < 1e-9) return vec2(0.0);
    n /= s;
    return n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
}

// Neighboring ids sit side by side in a planet, so they need a well-mixed hash.
uint hashId(uint x) {
    x = (x ^ (x >> 16)) * 0x7FEB352Du;
    x = (x ^ (x >> 15)) * 0x846CA68Bu;
    return x ^ (x >> 16);
}

void publish(uint i, uint id, vec3 p, float h, vec3 v, float rho, float tempK, float heating, uint mat, uint phase,
             uint clump, vec3 normal, float surface) {
    // Flag matter that is leaving Earth for good.
    vec3 d = p - fr.planet.xyz;
    vec3 dv = v - fr.planetVel.xyz;
    float r = length(d);
    bool escaping = r > 1.3 * fr.planet.w && 0.5 * dot(dv, dv) > fr.planetVel.w / max(r, 1e-3);
    outp[i].posH = vec4(p, h);
    outp[i].attr = uvec4(packHalf2x16(vec2(tempK * 1e-3, length(v))), packHalf2x16(vec2(rho, heating)),
                         mat | (phase << 4) | (clump << 8) | (escaping ? 1u << 13 : 0u) |
                             (uint(clamp(surface, 0.0, 1.0) * 255.0) << 16) | (hashId(id) & 0xFF000000u),
                         packSnorm2x16(octEncodeN(normal)));
    float z = dot(p - fr.camPos.xyz, fr.camForward.xyz);
    float k = clamp(log(max(z, fr.range.x) / fr.range.x) * fr.range.z, 0.0, 1.0);
    depthKey[i] = uint((1.0 - k) * 262143.0);  // ascending sort = back to front
    depthIndex[i] = i;
}

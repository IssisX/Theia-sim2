// Writes renderer particles and their depth keys from either source.
#include "particle.glsl"
layout(std430, set = 0, binding = 8) readonly buffer RampBlock { vec4 ramp[]; };
#include "look.glsl"
layout(std430, set = 0, binding = 1) buffer OutBlock { RenderParticle outp[]; };
layout(std430, set = 0, binding = 2) writeonly buffer KeyBlock { uint depthKey[]; };
layout(std430, set = 0, binding = 3) writeonly buffer IndexBlock { uint depthIndex[]; };

// Draw lists of the hard balls: [0, n) rock, [n, 2n) iron when the core is a layer of its own, [2n, 3n) what may throw
// a shadow.
layout(std430, set = 0, binding = 4) writeonly buffer VisibleBlock { uint visible[]; };
layout(std430, set = 0, binding = 5) buffer DrawBlock { uint drawArgs[]; };  // three indexed indirect commands
layout(std430, set = 0, binding = 6) buffer GroundBlock { int groundBin[]; };
layout(std430, set = 0, binding = 7) buffer LampBlock { int lamp[]; };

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

// On the ground, see render_types.h. `d`, `dv`: position and velocity against Earth's.
void probeGround(vec3 d, vec3 dv, float rho) {
    float r = length(d);
    if (r > 1.5 * fr.planet.w && r < 12.0) {
        ivec3 way = ivec3(d * (SKY_WAY / r));
        atomicAdd(groundBin[SKY_OFFSET], 1);
        for (uint k = 0u; k < 3u; ++k) atomicAdd(groundBin[SKY_OFFSET + 1u + k], way[k]);
    }
    float height = dot(d, fr.ground.xyz);
    vec3 side = d - height * fr.ground.xyz;
    if (height <= 0.0 || dot(side, side) > fr.ground.w * fr.ground.w || condensedShare(rho) < 0.5) return;
    uint o = min(uint(height / fr.groundLook.x), GROUND_BINS - 1u) * GROUND_WORDS;
    atomicAdd(groundBin[o], 1);
    atomicMax(groundBin[o + 1u], int(height * GROUND_HEIGHT));
    ivec3 v = ivec3(clamp(dv, -8.0, 8.0) * GROUND_SPEED);
    atomicAdd(groundBin[o + 2u], v.x);
    atomicAdd(groundBin[o + 3u], v.y);
    atomicAdd(groundBin[o + 4u], v.z);
}

// Adds what a particle gives off to the cell it is in, unless it is covered by others.
void shine(vec3 d, Look l, float shown) {
    vec3 at = d / LAMP_CELL + 0.5 * float(LAMP_CELLS);
    if (any(lessThan(at, vec3(0.0))) || any(greaterThanEqual(at, vec3(float(LAMP_CELLS))))) return;
    float r = ballRadius(l.rho, l.iron);
    vec3 c = thermalGlow(l).rgb * shockGain(l);
    c /= 1.0 + 0.25 * max(c.r, max(c.g, c.b));  // as the balls are drawn
    c *= shown * r * r;
    float w = (c.r + c.g + c.b) * LAMP_UNIT;
    if (w < 1.0) return;
    ivec3 cell = ivec3(at);
    uint o = LAMP_HEAD + MAX_LAMPS * LAMP_WORDS + uint(cell.x + LAMP_CELLS * (cell.y + LAMP_CELLS * cell.z)) * LAMP_CELL_WORDS;
    ivec3 light = ivec3(c * LAMP_UNIT), lean = ivec3((at - vec3(cell) - 0.5) * w);
    for (uint k = 0u; k < 3u; ++k) {
        atomicAdd(lamp[o + k], light[k]);
        atomicAdd(lamp[o + 3u + k], lean[k]);
    }
    atomicAdd(lamp[o + 6u], int(w));
}

// Queues a particle for the sun's view unless others hide it there.
void listShadow(uint i, vec3 d, float rho, float surface, vec3 normal, bool iron) {
    if (abs(dot(d, fr.sunRight.xyz)) > SHADOW_HALF || abs(dot(d, fr.sunUp.xyz)) > SHADOW_HALF) return;
    if ((iron ? rho > 0.345 : condensedShare(rho) > 0.5) &&
        (surface < 0.05 || (surface > 0.15 && dot(normal, fr.sun.xyz) < -0.2 * length(normal)))) return;
    visible[2u * fr.mode.z + atomicAdd(drawArgs[10], 6u) / 6u] = i;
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
    if (fr.ground.w > 0.0) probeGround(d, dv, b.x);
    if (grounded() && fr.quality.y < 1.0) {
        Look l = unpackLook(outp[i]);
        // In a body only the skin shines outward. A single drop shows its whole face.
        float shown = mix(1.0, fr.groundLook.w * smoothstep(0.12, 0.32, l.surface), condensedShare(l.rho));
        if (shown > 0.0) shine(d, l, shown);
        listShadow(i, d, b.x, l.surface, normal, l.iron);
    }
}

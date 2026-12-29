// Writes renderer particles and their depth keys from either source.
#include "particle.glsl"
layout(std430, set = 0, binding = 8) readonly buffer RampBlock { vec4 ramp[]; };
#include "front.glsl"
#include "look.glsl"
#include "shock.glsl"
#include "rain.glsl"
#include "vapor.glsl"
#include "drift.glsl"
layout(std430, set = 0, binding = 1) buffer OutBlock { RenderParticle outp[]; };
layout(std430, set = 0, binding = 2) writeonly buffer KeyBlock { uint depthKey[]; };
layout(std430, set = 0, binding = 3) writeonly buffer IndexBlock { uint depthIndex[]; };

// Draw lists: [0, n) hard balls of rock, [n, 2n) of iron when the core is a layer of its own, [2n, 3n) what may throw
// a shadow, [3n, 5n) what shines in a shock, with how it moves, [5n, 6n) where rock lands. From 10 n on what is cloud.
layout(std430, set = 0, binding = 4) writeonly buffer VisibleBlock { uint visible[]; };
layout(std430, set = 0, binding = 5) buffer DrawBlock { uint drawArgs[]; };  // an indexed indirect command each
layout(std430, set = 0, binding = 6) buffer GroundBlock { int groundBin[]; };
layout(std430, set = 0, binding = 7) buffer LampBlock { int lamp[]; };
layout(std430, set = 0, binding = 9) readonly buffer CrustBlock { uint crustOf[]; };  // see core/crust.h, a byte for each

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

// Adds what a particle gives off to the cell it is in, unless it is covered by others. `vapor`: how much of it is cloud.
void shine(vec3 d, Look l, float shown, float vapor) {
    vec3 at = d / LAMP_CELL + 0.5 * float(LAMP_CELLS);
    if (any(lessThan(at, vec3(0.0))) || any(greaterThanEqual(at, vec3(float(LAMP_CELLS))))) return;
    float r = ballRadius(l.rho, l.iron);
    vec3 c = grounded() ? thermalGlow(l).rgb * (1.0 - vapor) : vec3(0.0);  // from afar only a shock and the cloud outshine the sun
    c /= 1.0 + 0.25 * max(c.r, max(c.g, c.b));  // as the balls are drawn
    if (fr.shock.x > 0.0 || l.rain) {
        vec3 s = shockGlow(l);
        c += s * (3.0 / (1.0 + 0.25 * max(s.r, max(s.g, s.b))));
    }
    c *= shown;
    if (vapor > 0.0) {  // the outside of the cloud, as far as it is dense enough to shine
        l.tempK = vaporSeen(l.rho, l.tempK);
        l.iron = false;
        c += thermalGlow(l).rgb * (vapor * 0.3 * smoothstep(0.12, 0.32, l.surface) * (1.0 - exp(-2.0 * r * fr.vapor.y * l.rho)));
    }
    c *= r * r;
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

// Queues where rock lands, unless that is behind Earth.
void listLanding(uint i, vec3 d, vec3 rel) {
    if (dot(d, rel) < 0.5 * length(d) * length(rel)) visible[5u * fr.mode.z + atomicAdd(drawArgs[20], 6u) / 6u] = i;
}

// Queues what is part of the cloud, and how it moves against Earth.
void listVapor(uint i, vec3 dv) {
    uint n = atomicAdd(drawArgs[VAPOR_ARGS + 3u], 1u), k = VAPOR_LIST * fr.mode.z + 2u * n;
    if ((n & 63u) == 0u) atomicAdd(drawArgs[VAPOR_ARGS], 1u);
    visible[k] = i;
    visible[k + 1u] = packMotion(dv);
}

// Queues what may lie on the surface of a sea of lava or right above it, and how it moves against Earth.
void listSea(uint i, vec3 dv, bool above) {
    uint n = atomicAdd(drawArgs[SEA_ARGS + 3u], 1u), k = SEA_LIST * fr.mode.z + 2u * n;
    if ((n & 63u) == 0u) atomicAdd(drawArgs[SEA_ARGS], 1u);
    visible[k] = i;
    visible[k + 1u] = packDrift(dv) | (above ? SEA_ABOVE : 0u);
}

// Queues what is in a shock front, wherever in a body it is, and how it moves against Earth.
void listFront(uint i, vec3 rel, float z, vec3 dv, float loose, uint shown) {
    if (z < fr.range.x || frontLight(shown, loose) < 0.004) return;
    vec2 half_ = vec2(fr.camRight.w, 1.0) / fr.camPos.w;
    vec2 at = vec2(dot(rel, fr.camRight.xyz), -dot(rel, fr.camUp.xyz)) + vec2(fr.camUp.w, fr.camForward.w) * half_ * z;
    if (any(greaterThan(abs(at), half_ * z + 0.2))) return;
    uint k = 3u * fr.mode.z + atomicAdd(drawArgs[15], 6u) / 3u;
    visible[k] = i;
    visible[k + 1u] = packMotion(dv);
}

// Queues a particle for the sun's view unless others hide it there.
void listShadow(uint i, vec3 d, float rho, float surface, vec3 normal, bool iron) {
    if (abs(dot(d, fr.sunRight.xyz)) > SHADOW_HALF || abs(dot(d, fr.sunUp.xyz)) > SHADOW_HALF) return;
    if ((iron ? rho > 0.345 : condensedShare(rho) > 0.5) &&
        (surface < 0.05 || (surface > 0.15 && dot(normal, fr.sun.xyz) < -0.2 * length(normal)))) return;
    visible[2u * fr.mode.z + atomicAdd(drawArgs[10], 6u) / 6u] = i;
}

// Fronts are noted a little before all of them has gone through. So the picture shows them this much later. A landing
// shows as soon as the rock is there.
const float FRONT_LAG = 0.05;
float frontLag(vec3 front, vec3 p, float rho, float surface) {
    return landed(front, length(p - fr.planet.xyz), rho, surface) ? 0.0 : FRONT_LAG;
}

// What a black hole has swallowed is out of sight, and whatever hangs on it finds it torn away.
void publishGone(uint i, float h, uint mat) {
    outp[i].posH = vec4(vec3(1e6), h);
    outp[i].attr = uvec4(0u, 0u, mat, packSnorm2x16(vec2(0.0)));
    depthKey[i] = 0u;
    depthIndex[i] = i;
}

// `front`: time since the last shock, its energy, and whether that is known (1) or made from the heat (0). `fresh`: share of the new values to show, the rest stays what the
// previous frame showed.
void publish(uint i, vec3 p, float h, vec3 v, float rho, float tempK, vec3 front, uint mat, uint phase, uint clump,
             vec3 normal, float surface, float fresh) {
    // Flag matter that is leaving Earth for good.
    vec3 d = p - fr.planet.xyz;
    vec3 dv = v - fr.planetVel.xyz;
    float r = length(d);
    bool escaping = r > 1.3 * fr.planet.w && dot(d, dv) > 0.0 && 0.5 * dot(dv, dv) > fr.planetVel.w / max(r, 1e-3);
    vec2 a = vec2(tempK * 1e-3, length(v));
    float rim = clamp(surface, 0.0, 1.0) * 255.0;
    if (fresh < 1.0) {
        RenderParticle old = outp[i];
        h = mix(old.posH.w, h, fresh);
        a = mix(unpackHalf2x16(old.attr.x), a, fresh);
        rho = mix(lowerHalf(old.attr.y), rho, fresh);
        float was = float((old.attr.z >> 16) & 255u);
        rim = rim > was ? ceil(mix(was, rim, fresh)) : floor(mix(was, rim, fresh));  // never stops short of it
        normal = mix(octDecodeN(unpackSnorm2x16(old.attr.w)), normal / max(length(normal), 1e-6), fresh);
    }
    float loose = 1.0 - condensedShare(rho), lag = frontLag(front, p, rho, surface);
    float vapor = 0.0;
    if (fr.vapor.x > 0.0) {
        float reach = vaporReach(d);
        vapor = vaporShare(rho, a.x * 1e3) * reach;
        // Nobody sees into the depths of a body.
        if (max(vapor, loose * reach * fr.vapor.z) > 0.004 && (loose > 0.5 || rim > 12.0)) listVapor(i, dv);
        vapor *= fr.vapor.x;
    }
    if (fr.sea.x > 0.0 && (rim > 10.0 || loose > 0.02)) listSea(i, dv, loose > 0.5);
    uint shown = packShown(front.x - lag, front.y);
    bool landing = lag == 0.0 && shown != 0u, falling = false;
    if (!landing) {
        uint burning = packBurn(burn(r, -dot(d, dv) / max(r, 1e-3)) * loose * (1.0 - vapor));  // gas falls without a flame
        falling = burning > 255u && frontLight(burning, loose) > fr.shock.x * frontLight(shown, loose);
        if (falling) shown = burning;
    }
    outp[i].posH = vec4(p, h);
    outp[i].attr = uvec4(packHalf2x16(a), packHalf2x16(vec2(rho, 0.0)) | shown << 16,
                         mat | (phase << 4) | (clump << 8) | (escaping ? 1u << 13 : 0u) |
                             (landing || falling ? 1u << 14 : 0u) | (uint(rim) << 16) |
                             ((crustOf[i >> 2] >> ((i & 3u) * 8u)) << 24),
                         packSnorm2x16(octEncodeN(normal)));
    vec3 rel = p - fr.camPos.xyz;
    float z = dot(rel, fr.camForward.xyz);
    // Drops turn into cloud one by one.
    if (fr.quality.y < 1.0 && vapor < 0.25 + 0.5 * float(hashId(i) >> 24) / 255.0) listBall(i, rel, z, rho, rim / 255.0, normal, (mat & 1u) != 0u);
    bool gone = cutOpen() && aboveCut(p) > 0.0;  // with the half that is cut off
    if (landing && !gone) listLanding(i, d, rel);
    else if ((fr.shock.y > 0.0 || falling) && !gone) listFront(i, rel, z, dv, loose, shown);
    if (fr.quality.y > 0.0) {
        float k = clamp(log(max(z, fr.range.x) / fr.range.x) * fr.range.z, 0.0, 1.0);
        depthKey[i] = uint((1.0 - k) * 262143.0);  // ascending sort = back to front
        depthIndex[i] = i;
    }
    if (fr.ground.w > 0.0) probeGround(d, dv, rho);
    if (fr.lamps.x > 0.0 && (grounded() || shown != 0u || vapor > 0.0)) {
        Look l = unpackLook(outp[i]);
        // In a body only the skin shines outward. A single drop shows its whole face.
        float shown = mix(1.0, 0.3 * smoothstep(0.12, 0.32, l.surface), condensedShare(l.rho));
        if (landing) shown = 1.0;
        if (shown > 0.0 && !gone) shine(landing ? d * (1.0 + 0.12 / r) : d, l, shown, vapor);  // a fireball stands above the ground
        if (grounded()) listShadow(i, d, rho, l.surface, normal, l.iron);
    }
}

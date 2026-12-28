#version 460
// A particle as a piece of its planet. While the planet is whole, every piece lies in the one ball that it is, stretched
// by the tides, and nobody sees where a piece ends. What a blow heats or throws out comes loose: its piece curls up into
// the lump of rock that it then is, with the same crust on it.
#include "particle_color.glsl"
#include "front.glsl"
#include "shock.glsl"
#include "world.glsl"
#include "relief.glsl"
#include "lamps.glsl"
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };

layout(location = 0) out vec3 vWay;          // along the ray, as the planet was built. 1 long = up to the square
layout(location = 1) flat out vec4 vEye;     // the eye, from the center of the ball that the piece is part of; its radius
layout(location = 2) flat out vec4 vAxis;    // from the planet's center to the particle's home; how far along it the
                                             // center of that ball is
layout(location = 3) flat out vec4 vForm;    // how far along it the middle of the piece is, how far the piece reaches from
                                             // there, how broken it is, view depth of the square
layout(location = 4) flat out vec4 vOwn;     // Kelvin and how much it has suffered, or the paint of a data view. w: dimmed,
                                             // below the size of a pixel
layout(location = 5) flat out vec3 vShock;   // light of a shock in it
layout(location = 6) flat out vec4 vLamps;   // light of the hot matter around, and how much the piece is part of a body
layout(location = 7) flat out vec4 vBody;    // which way the surface of that body looks; what kind of matter this is
layout(location = 8) flat out vec4 vTumble;  // how a lump lies, a unit quaternion

void main() {
    uint id = visible[uint(gl_VertexIndex) >> 2];
    RenderParticle p = part[id];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    Look l = unpackLook(p);
    uint who = l.material >> 1, f = fitOf(l.material);
    uvec2 w = home[id];
    vec3 h = homeOf(w);
    float deep = max(length(h), 1e-4);
    vec3 axis = h / deep;
    float edge = l.iron ? fr.world[who].y : fr.world[who].x;

    vec3 here = p.posH.xyz, fitted = fit[f].xyz + turnedBy(f, h);
    float off = length(here - fitted) / fr.world[who].z, hotter = l.tempK / max(homeHeat(w), 1.0);
    float condensed = condensedShare(l.rho);
    float whole = (1.0 - smoothstep(1.12, 1.7, hotter)) * condensed * (1.0 - smoothstep(1.4, 3.5, off)) *
                  smoothstep(0.12, 0.30, wholeShare(f));
    float broken = 1.0 - whole;
    vec3 at = mix(fitted, here, max(smoothstep(0.5, 1.3, off), broken));

    float z = dot(at - fr.camPos.xyz, fr.camForward.xyz), pixel = z * 2.0 / (fr.camPos.w * fr.target.y);
    // Lumps below a pixel stay a pixel wide and dim instead of flickering.
    float real = ballRadius(l.rho, l.iron), r = max(real, 0.8 * pixel);
    float ball = 1.0 / mix(1.0 / edge, 1.0 / r, broken), relief = l.iron ? 0.0 : fr.world[who].x * RELIEF_HIGH * whole;
    float top = mix(min(deep + 0.62 * real, edge), deep + r, broken), middle = mix(top + relief, deep, broken);
    float reach = mix(1.2, 1.6, broken) * r;
    float stretch = 1.04 * max(length(fit[f + 1u].xyz), max(length(fit[f + 2u].xyz), length(fit[f + 3u].xyz)));
    float wide = stretch * mix(reach, 1.12 * r, broken);
    at += turnedBy(f, axis * (middle - deep));
    z = dot(at - fr.camPos.xyz, fr.camForward.xyz);

    vec3 corner_ = at + (fr.camRight.xyz * corner.x + fr.camUp.xyz * corner.y) * wide;
    vWay = turnedBack(f, corner_ - fr.camPos.xyz);
    vEye = vec4(axis * (middle - top + ball) + turnedBack(f, fr.camPos.xyz - at), ball);
    vAxis = vec4(axis, top - ball);
    vForm = vec4(middle, reach, broken, z);
    vOwn = vec4(fr.mode.x == VIEW_THERMAL ? vec3(l.tempK, smoothstep(1.02, 1.5, hotter), 0.0) : markColor(dataColor(p, l), l), real / r);
    vShock = fr.shock.x > 0.0 || l.rain ? shockGlow(l) : vec3(0.0);
    vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w));
    float body = condensed * smoothstep(0.12, 0.32, l.surface);
    vLamps = vec4(fr.lamps.x > 0.0 && (gl_VertexIndex & 1) == 0 ? lampsAt(here, n, body) : vec3(0.0), body);
    vBody = vec4(n, float(l.material));
    uint dice = hashId(id);
    vTumble = normalize(vec4(dice & 255u, (dice >> 8) & 255u, (dice >> 16) & 255u, dice >> 24) / 127.5 - 0.998);

    gl_Position = fr.viewProj * vec4(corner_, 1.0);
    gl_Position.z = gl_Position.w * min(fr.range.x / max(z - wide, 1e-6), 1.0);
}

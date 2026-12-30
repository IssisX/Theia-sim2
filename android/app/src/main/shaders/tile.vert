#version 460
// A particle as a piece of the crust, around the holes in the closed skin and on what lies below them, see
// world_pieces.comp: a round part of the ball that its planet is, as large as the particle.
#include "particle_color.glsl"
#include "front.glsl"
#include "shock.glsl"
#include "world.glsl"
#include "relief.glsl"
#include "lamps.glsl"
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };

layout(location = 0) out vec3 vWay;         // from the eye to the frame, as the planet was built
layout(location = 1) flat out vec4 vEye;    // the eye from the center of the ball that the piece is part of; its radius
layout(location = 2) flat out vec4 vAxis;   // from the planet's center to the particle's home; how far along it the middle
                                            // of the piece is
layout(location = 3) flat out vec4 vForm;   // how far along it the center of that ball is, how far the piece reaches from
                                            // its middle, what kind of matter this is, view depth of the frame
layout(location = 4) flat out vec4 vOwn;    // Kelvin, that as a share of what it was, its paint in painted(); or the color of a data view
layout(location = 5) flat out vec3 vShock;  // light of a shock in it
layout(location = 6) flat out vec3 vLamps;  // light of the hot matter around

void main() {
    uint id = visible[(uint(gl_VertexIndex) >> 2) + fr.mode.z];
    RenderParticle p = part[id];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    Look l = unpackLook(p);
    uint who = l.material >> 1, f = fitOf(l.material);
    uvec2 w = home[id];
    vec3 h = homeOf(w);
    float deep = max(length(h), 1e-4), edge = l.iron ? fr.world[who].y : fr.world[who].x;
    vec3 axis = h / deep;

    float real = ballRadius(l.rho, l.iron), pixel = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz) * 2.0 / (fr.camPos.w * fr.target.y);
    float r = max(real, 0.8 * pixel), top = min(deep + 0.62 * real, edge), middle = top + (l.iron ? 0.0 : edge * RELIEF_HIGH);
    float wide = 1.2 * r * 1.04 * max(length(fit[f + 1u].xyz), max(length(fit[f + 2u].xyz), length(fit[f + 3u].xyz)));
    vec3 at = p.posH.xyz + turnedBy(f, axis * (middle - deep));
    float z = dot(at - fr.camPos.xyz, fr.camForward.xyz);

    vec3 corner_ = at + (fr.camRight.xyz * corner.x + fr.camUp.xyz * corner.y) * wide;
    vWay = turnedBack(f, corner_ - fr.camPos.xyz);
    vEye = vec4(axis * (middle - top + edge) + turnedBack(f, fr.camPos.xyz - at), edge);
    vAxis = vec4(axis, middle);
    vForm = vec4(top - edge, 1.2 * r, float(l.material), z);
    vOwn = filmed() ? vec4(l.tempK, l.tempK / max(homeHeat(w), 1.0), painted() ? packPaint(markColor(paintOf(p, l), l)) : 0.0, 0.0) : vec4(markColor(dataColor(p, l), l), 0.0);
    vShock = fr.shock.x > 0.0 || l.rain ? shockGlow(l) : vec3(0.0);
    vLamps = fr.lamps.x > 0.0 && (gl_VertexIndex & 1) == 0 ? lampsAt(p.posH.xyz, normalize(squareTo(f, axis)), 1.0) : vec3(0.0);

    gl_Position = fr.viewProj * vec4(corner_, 1.0);
    gl_Position.z = gl_Position.w * min(fr.range.x / max(z - wide, 1e-6), 1.0);
}

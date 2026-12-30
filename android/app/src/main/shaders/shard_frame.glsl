// The frame around a handful of broken rocks, see shard.vert. FIND: only what shard_find.frag needs. Never where something is cut open.
#include "particle_color.glsl"
#include "front.glsl"
#include "shock.glsl"
#include "world.glsl"
#include "lamps.glsl"
#define NET_BINDING 9
#define KNOT_BINDING 10
#define CORNER_BINDING 11
#include "net.glsl"
layout(std430, set = 0, binding = 4) readonly buffer VisibleBlock { uint visible[]; };

layout(location = 0) out vec3 vWay;         // from the eye to the frame, as the rocks lie, in their size
layout(location = 1) flat out vec4 vEye;    // the eye from their middle, the same way; view depth of the frame
#ifdef FIND
layout(location = 2) flat out vec2 vHow;    // how many rocks there are, and how round
layout(location = 3) flat out uint vWho;
#else
layout(location = 2) flat out vec4 vTurn;   // how they lie, a unit quaternion
layout(location = 3) flat out vec4 vOwn;    // Kelvin and its paint in painted(), or the color of a data view; dimmed, below the size of a pixel
layout(location = 4) flat out vec4 vShock;  // light of a shock in it; how far it flies free
layout(location = 5) flat out vec4 vLamps;  // light of the hot matter around, and how much it is part of a body
layout(location = 6) flat out vec4 vBody;   // which way the surface of that body looks; radius in pixels
layout(location = 7) flat out uvec2 vKind;  // which particle; what kind of matter this is
layout(location = 8) flat out vec4 vCell;   // on a cut: where it was at home, and its radius (0 = not on a cut)
#endif

invariant gl_Position;  // the frame of a rock that is in front covers the same dots again

vec4 then(vec4 a, vec4 b) { return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
vec3 turn(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }

void main() {
    uint id = visible[(uint(gl_VertexIndex) >> 2) + fr.mode.z];
    RenderParticle p = part[id];
    vec2 corner = vec2(gl_VertexIndex & 1, (gl_VertexIndex >> 1) & 1) * 2.0 - 1.0;
    Look l = unpackLook(p);
    float z = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz), pixel = z * 2.0 / (fr.camPos.w * fr.target.y);
    // Below a pixel it stays a pixel wide and dims instead of flickering.
    float real = ballRadius(l.rho, l.iron), r = max(real, 0.8 * pixel);

    vec3 n = octDecodeN(unpackSnorm2x16(p.attr.w));
    if (drawnOut(l.material >> 1)) {
        // What fills a hole in the skin does not stand out from it, and is not to be seen anywhere else. Farther away from the
        // eye and larger by as much it looks the same, but the skin hides it.
        float sound, there;
        underSkin(id, p, sound, there);
        vec3 off = p.posH.xyz - n * (r * there * smoothstep(0.12, 0.32, l.surface)) - fr.camPos.xyz;
        float back = 1.0 + 1.5 * r / max(dot(off, fr.camForward.xyz), r);
        p.posH.xyz = fr.camPos.xyz + off * back;
        real *= back;
        r *= back;
        pixel *= back;
        z = dot(p.posH.xyz - fr.camPos.xyz, fr.camForward.xyz);
    }
    float body = condensedShare(l.rho) * smoothstep(0.12, 0.32, l.surface), free = 1.0 - condensedShare(l.rho);
    bool cell = free < 0.5 && onCut(p.posH.xyz, r);
#ifndef FIND
    vCell = vec4(0.0);
    if (cell) {
        // Whether it still lies where its planet had it decides how the edge of the planet is found. The skin says where
        // that is now, not the particle: some have strayed by themselves.
        uvec2 w = home[id];
        vec3 h = homeOf(w);
        float closed, over, usual, edge = l.iron ? fr.world[l.material >> 1].y : fr.world[l.material >> 1].x;
        float missing = missingHeat(l.material, w, length(h) / edge, usual);
        vec3 away = turnedBack(fitOf(l.material), strayed(l.material, p.posH.xyz, h, closed, over));
        float hotter = (l.tempK + missing) / usual;
        float sound = (1.0 - smoothstep(1.12, 1.7, hotter)) * smoothstep(0.12, 0.30, wholeShare(fitOf(l.material)));
        vCell = vec4(h + away * smoothstep(0.5, 0.72, closed), r);
        n = vec3(sound, 0.0, 1.0);
        body = 1.0;
        l.tempK += missing * (1.0 - smoothstep(1.7, 3.0, hotter));
    }
#endif
    uint dice = hashId(id);
    vec4 q = normalize(vec4(dice & 255u, (dice >> 8) & 255u, (dice >> 16) & 255u, dice >> 24) / 127.5 - 0.998);
    if (free > 0.5) {
        uint other = hashId(dice);
        float half_ = 3.14159265 * fr.lamps.z * float(8u + (other & 255u) % 40u);  // whole turns, so that it closes
        vec3 axis = normalize(vec3((other >> 8) & 255u, (other >> 16) & 255u, other >> 24) / 127.5 - 0.998);
        q = then(q, vec4(axis * sin(half_), cos(half_)));
    }

    float wide = (cell ? CELL_REACH : mix(1.16, 1.42, free)) * r;
    vec3 at = p.posH.xyz + (fr.camRight.xyz * corner.x + fr.camUp.xyz * corner.y) * wide;
    vWay = turn(q, at - fr.camPos.xyz) / r;
    vEye = vec4(turn(q, fr.camPos.xyz - p.posH.xyz) / r, z);
#ifdef FIND
    float molten = filmed() ? smoothstep(2155.0, 3800.0, l.tempK) : 0.0;
    vHow = vec2(free > 0.5 && r / pixel > 2.5 ? 4.0 : 1.0, molten);
    vWho = id;
#else
    vTurn = q;
    vOwn = vec4(filmed() ? vec3(l.tempK, painted() ? packPaint(markColor(paintOf(p, l), l)) : 0.0, 0.0) : markColor(dataColor(p, l), l), real / r);
    vShock = vec4(fr.shock.x > 0.0 || l.rain ? shockGlow(l) : vec3(0.0), free);
    vLamps = vec4(fr.lamps.x > 0.0 && (gl_VertexIndex & 1) == 0 && !cell ? lampsAt(p.posH.xyz, n, body) : vec3(0.0), body);
    vBody = vec4(n, r / pixel);  // on a cut: how much it still lies where its planet had it, -, -
    vKind = uvec2(id, l.material);
#endif

    gl_Position = fr.viewProj * vec4(at, 1.0);
    gl_Position.z = gl_Position.w * min(fr.range.x / max(z - wide, 1e-6), 1.0);
}

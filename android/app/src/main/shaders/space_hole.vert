#version 460
// A black hole: as much of the picture as its disc and the thread of light around it may cover. pc.which: which one.
#include "space.glsl"
#include "lens.glsl"
#include "cover.glsl"
#include "disc.glsl"

void main() {
    vec4 hole = fr.hole[pc.which], box = EVERYWHERE;  // another hole bends all that comes from this one
    if (fr.hole[1].w <= 0.0) box = boxOf(hole.xyz - fr.camPos.xyz, hole.w * discReach(pc.which));
    gl_Position = cornerOf(box, gl_VertexIndex, pc.texel);
}

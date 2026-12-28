#version 460
// The net over a sea of lava, see sea_knots.comp.
#include "particle.glsl"
#define SEA_SET 3
#define SEA_ACCESS readonly
#include "sea.glsl"
layout(location = 0) out vec4 vAt;      // place, how closed the sea is
layout(location = 1) out vec4 vNormal;  // and Kelvin
layout(location = 2) out vec4 vLight;
layout(location = 3) flat out uint vBody;

void main() {
    SeaKnot q = sea[uint(gl_VertexIndex) + uint(gl_InstanceIndex) * SEA_KNOTS];
    vAt = q.at;
    vNormal = q.way;
    vLight = q.light;
    vBody = uint(gl_InstanceIndex);
    gl_Position = q.at.w > 0.0 ? fr.viewProj * vec4(q.at.xyz, 1.0) : vec4(0.0, 0.0, -1.0, 1.0);
    if (q.at.w > 0.0) gl_Position.z = fr.range.x;  // near is 1, as for all other matter
}

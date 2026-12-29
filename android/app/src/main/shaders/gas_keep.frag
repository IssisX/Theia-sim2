#version 460
// How far away the gas of each dot is, how opaque it is, and what tells how its depths differ there, see gas.frag: kept from before
// gas_lay.frag changes the picture of that.
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(location = 0) out vec4 outOwn;
void main() { outOwn = texelFetch(depthTex, ivec2(gl_FragCoord.xy), 0).xwyz; }

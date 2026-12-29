#version 460
// How far away the gas of each dot is, by its opacity, and how opaque it is: kept from before gas_lay.frag changes the picture of that.
layout(set = 1, binding = 1) uniform sampler2D depthTex;
layout(location = 0) out vec2 outOwn;
void main() { outOwn = texelFetch(depthTex, ivec2(gl_FragCoord.xy), 0).xw; }

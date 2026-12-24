#extension GL_GOOGLE_include_directive : require
#include "gpu_types.h"
layout(std430, set = 0, binding = 0) readonly buffer KeysIn { uint keysIn[]; };
layout(std430, set = 0, binding = 1) readonly buffer ValsIn { uint valsIn[]; };
layout(std430, set = 0, binding = 2) writeonly buffer KeysOut { uint keysOut[]; };
layout(std430, set = 0, binding = 3) writeonly buffer ValsOut { uint valsOut[]; };
layout(std430, set = 0, binding = 4) buffer Counts { uint counts[]; };   // [digit * blocks + block]
layout(std430, set = 0, binding = 5) buffer Tops { uint tops[]; };
layout(push_constant) uniform Push {
    uint n;
    uint shift;
    uint blocks;
} pc;
uint digitOf(uint key) { return (key >> pc.shift) & (RADIX_BINS - 1u); }

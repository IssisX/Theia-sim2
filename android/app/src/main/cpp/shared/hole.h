// The pull of a black hole, compiled as GLSL for the solver and as C++, like eos.h.
//
// Close to a hole Newton's law is wrong: orbits turn about it, and there is no way back from too near. A little formula by
// Wegg (2012, arXiv:1202.5336, his potential C) puts that right within a hundredth for matter that falls in from far
// away, which is what gets close here. Without a horizon worth speaking of it is Newton's law.
#ifndef THEIA_SHARED_HOLE_H
#define THEIA_SHARED_HOLE_H

#include "eos.h"

#ifdef __cplusplus
namespace theia {
#endif

#define HOLE_BEND 6.93265299f   // 1 - his alpha, that is 1 + 4/3 (2 + sqrt 6)
#define HOLE_INNER 0.39897949f  // his R_x in horizons, (4 sqrt 6 - 9) / 2
#define HOLE_OUTER 2.53197265f  // his -R_y in horizons, 2/3 (2 sqrt 6 - 3), times two

// Potential of a hole of mass one times distance: -1 far away. `x`: horizon / distance.
EOS_FN float holeDepth(float x) {
    return -1.0f - x * (HOLE_BEND * HOLE_INNER / (1.0f - HOLE_INNER * x) - 0.5f * HOLE_OUTER);
}
// Pull of a hole of mass one times the distance squared: 1 far away.
EOS_FN float holeGrip(float x) {
    float y = HOLE_INNER * x, d = 1.0f / (1.0f - y);
    return 1.0f + HOLE_BEND * y * (2.0f - y) * d * d - HOLE_OUTER * x;
}

#ifdef __cplusplus
}  // namespace theia
#endif
#endif

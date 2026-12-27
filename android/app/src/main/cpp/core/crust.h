// The crust of the planets before the impact: darker and lighter slabs of rock with seams between them. It is painted on
// the matter, particle by particle, so it turns with a planet and tears with it. The physics knows nothing of it.
#pragma once
#include <cstdint>

#include "core/math.h"

namespace theia {

// How matter without a mark is noted. Less is darker, more is lighter, and the most is a seam.
constexpr uint8_t kPlain = 128;

// In Earth radii. A place in it is told from its center.
struct RoundPlanet {
    double radius = 0, coreRadius = 0;
    double spacing = 0;  // of its particles: nothing finer than a few of them can be seen
    uint32_t seed = 0;
};

uint8_t crustAt(const Vec3f& p, bool iron, const RoundPlanet& planet);

}  // namespace theia

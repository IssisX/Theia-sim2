// A net spanned over the outermost particles of each layer, by which a planet's crust is drawn as one closed skin. Every
// knot hangs on the few particles that are nearest to it, so the skin goes wherever the simulation takes its matter.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "core/math.h"
#include "shared/render_types.h"

namespace theia {

struct Net {
    struct Part {
        uint32_t firstKnot = 0, knots = 0, firstCorner = 0, cells = 0;  // cells along a side of the box, 0 = no net
    } of[FITS];                     // rock and iron of Earth, then of Theia or the next planet of a scene
    std::vector<uint32_t> knots;    // NET_WORDS for each, see shared/render_types.h
    std::vector<uint32_t> corners;  // six for each cell: two triangles of knots, turning left as seen from outside
};

// Adds a net around a ball. `outer`: where its outermost particles are, from its center, the first of them is `first`. What
// would go beyond NET_KNOTS or NET_CORNERS gets no net.
void spanNet(Net& net, int part, std::span<const Vec3f> outer, uint32_t first);

}  // namespace theia

// The glowing discs of black holes. What a hole takes in comes to light bit by bit, and fades the way the light of stars does
// that a hole has torn. All of it is told from the recorded moments, so that a run looks the same live and played back.
#pragma once
#include <array>
#include <vector>

#include "core/recorder.h"

namespace theia {

struct Disc {
    float glow = 0;         // 0 to 1
    float end = 0;          // how far out it reaches, in horizons
    Vec3f axis{0, 0, 1};    // about which that went around the hole what it took in
};

class Discs {
public:
    // Of each heavy point of a scene, at `time`: planets have none. `live`: the latest that the solver told, while a run is on.
    std::array<Disc, MAX_POINTS> at(const Recorder& recorder, const gpu::SimState* live, double time);

private:
    struct Fed {
        double light[3]{};  // that what has come in gives, mass per time
        double glow = 0, faster = 0;  // and how fast that rises
        double end = 0;
    };
    using Holes = std::array<Fed, MAX_POINTS>;
    struct Kept {
        uint64_t serial;
        Holes holes;
    };
    static void goOn(Holes& holes, const gpu::SimState& a, const gpu::SimState& b, double t, double span);

    std::vector<Kept> kept_;  // as it was at each recorded moment, as far as somebody has looked
};

}  // namespace theia

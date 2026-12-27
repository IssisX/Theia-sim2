// The moments when bodies hit each other, seen in what shock fronts give to the matter at the end of every cycle.
#pragma once
#include <cstdint>
#include <vector>

#include "core/math.h"

namespace theia {

struct Blast {
    double time = 0;   // when the fronts set out
    double power = 0;  // of the fronts at their peak, code units
    Vec3f center;      // where they set out
    double peak = 0;   // when that peak was
};

class BlastWatch {
public:
    // Where the watch stands after a moment, and all it takes to go on from there later. Of the blasts so far only the
    // last one can still change.
    struct Mark {
        double time = 0;   // of what was fed last
        double least = 0;  // the least power since the last blast, slowly forgotten
        bool rising = false;
        uint32_t count = 0;
        Blast last;
    };
    Mark mark(const std::vector<Blast>& blasts) const;
    // Back to that moment. What came later has not happened.
    void goBack(const Mark& to, std::vector<Blast>& blasts);
    // A mark for recordings that have none, as far as the power at that moment tells. 1e30: not even that is known.
    static Mark guess(double time, double power, const std::vector<Blast>& blasts);

    void reset() { now_ = {}; }
    double time() const { return now_.time; }
    // In time order. `scale` is the power of a usual impact. Returns true when `blasts` got a new one.
    bool feed(double time, double power, const Vec3f& center, double scale, std::vector<Blast>& blasts);

private:
    Mark now_;  // without what belongs to the blasts
};

}  // namespace theia

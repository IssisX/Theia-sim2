// The moments when bodies hit each other, seen in what shock fronts give to the matter at the end of every cycle.
#pragma once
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
    void reset();
    // Goes on from an earlier moment, when the fronts had this power. What came later has not happened.
    void goBack(double time, double power, std::vector<Blast>& blasts);
    double time() const { return time_; }  // of what was fed last
    // In time order. `scale` is the power of a usual impact. Returns true when `blasts` got a new one.
    bool feed(double time, double power, const Vec3f& center, double scale, std::vector<Blast>& blasts);

private:
    double time_ = 0, least_ = 0;  // the least power since the last blast, slowly forgotten
    bool rising_ = false;
};

}  // namespace theia

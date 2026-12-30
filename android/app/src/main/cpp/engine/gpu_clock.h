// What the GPU's clock says, in the time of the clock that the app goes by. Pure logic.
#pragma once
#include <algorithm>
#include <limits>

namespace theia {

// Nobody tells how far apart the two are. But the GPU begins nothing before it is handed over, and whatever is seen to be done has ended
// before: these two bounds come together within a few frames, and closer than a millisecond.
class GpuClock {
public:
    // One frame, in seconds: `begun` and `ended` by the GPU's clock, `handed` over and `seen` to be done by the app's.
    void learn(double begun, double ended, double handed, double seen) {
        apart_ = std::max(std::min(apart_, begun - handed), ended - seen);
    }
    double app(double gpu) const { return gpu - apart_; }

private:
    double apart_ = std::numeric_limits<double>::infinity();
};

}  // namespace theia

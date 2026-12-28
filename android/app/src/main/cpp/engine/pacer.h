// Display clock for live physics. The solver advances in uneven chunks, the picture must not: it
// moves at an even pace through the cycles that are finished while the solver works on the next one.
// Pure logic.
#pragma once

namespace theia {

class Pacer {
public:
    static constexpr double kSlack = 0.5;  // cycles picture and solver may drift apart, either way

    // Shows the latest finished cycle.
    void reset() { *this = Pacer{}; }

    // Once per frame, before the solver runs. `asked`: the pace the user wants, in cycles per second.
    void begin(double dt, double asked);
    // Whether the picture needs the cycle that has just been finished in this frame.
    bool wantsCycle() const { return clock_ + advance_ >= 1.0 - (bound_ ? kSlack : 0.0); }
    void handOver();
    // After the solver ran. `progress`: finished share of the cycle it works on. `made`: cycles of
    // progress in this frame, for which `load` of the frame's budget was spent. `limited`: the
    // budget is what stopped the solver.
    void end(double progress, double made, double load, bool limited);

    // Where the picture is: 0 = the last hand-over was due now, 1 = the next one is. Between
    // -kSlack and 1 + kSlack.
    double clock() const { return clock_; }
    // The moment to show, counted in cycles from two before the latest one handed over: 0 to 2, so
    // it always lies on the known way of the particles.
    double shown() const { return clock_ + kSlack; }
    bool behind() const { return bound_; }      // the solver cannot deliver what the user asked for
    double capacity() const { return capacity_; }  // cycles per second the solver can deliver, -1 = not known yet
    // Temperatures and the like are handed over once per cycle. Moving the shown values this share
    // of the way to the newest ones in every frame gets them there when the next ones arrive.
    double fresh() const { return fresh_; }

private:
    double clock_ = 1, advance_ = 0, dt_ = 0;
    double capacity_ = -1;
    double lead_ = 0;       // cycles the solver is ahead of the picture, smoothed
    bool bound_ = false;    // the solver cannot deliver what the user asked for
    bool arrived_ = false;  // a cycle was handed over in this frame
    double since_ = 0;      // cycles shown since then
    double fresh_ = 1;
};

}  // namespace theia

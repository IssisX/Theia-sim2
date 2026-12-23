// Display clock for live physics. The solver advances in uneven chunks, the picture must not: it
// moves at an even pace and may run up to half a step past either end of the interval being
// computed, where straight lines still describe the motion to well under a pixel. Pure logic.
#pragma once

namespace theia {

class Pacer {
public:
    static constexpr double kSlack = 0.5;  // steps

    // Shows the end of the last completed step.
    void reset() { *this = Pacer{}; }

    // Once per frame, before the solver runs. `asked`: the pace the user wants, in steps per second.
    void begin(double dt, double asked);
    // Whether the interval after the current, finished one is due in this frame.
    bool wantsStep() const { return clock_ + advance_ >= 1.0 - (bound_ ? kSlack : 0.0); }
    void nextInterval() { clock_ -= 1.0; }
    void stepDone() { arrived_ = true; }
    // After the solver ran. `progress`: finished share of the current interval's step. `made`: steps
    // of progress in this frame, for which `load` of the frame's budget was spent. `limited`: the
    // budget is what stopped the solver.
    void end(double progress, double made, double load, bool limited);

    double clock() const { return clock_; }      // shown moment: 0 = start of the interval, 1 = its end
    double advance() const { return advance_; }  // steps the picture moved on in the last frame
    // Temperatures and the like are only known at the end of a step. Moving the shown values this
    // share of the way to the newest ones in every frame gets them there when the next ones arrive.
    double fresh() const { return fresh_; }

private:
    double clock_ = 1, advance_ = 0, dt_ = 0;
    double capacity_ = -1;  // steps per second the solver can deliver, -1 = not known yet
    double lead_ = 0;       // steps the solver is ahead of the picture, smoothed
    bool bound_ = false;    // the solver cannot deliver what the user asked for
    bool arrived_ = false;  // a step was finished in this frame
    double since_ = 0;      // steps shown since the last one was finished
    double fresh_ = 1;
};

}  // namespace theia

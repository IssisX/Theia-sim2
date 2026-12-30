// Display clock for live physics. The solver advances in uneven chunks, the picture must not: it
// moves at an even pace through the cycles that are finished while the solver works on the next one.
// Pure logic.
#pragma once

#include <vector>

namespace theia {

class Pacer {
public:
    static constexpr double kSlack = 0.5;  // cycles picture and solver may drift apart, either way

    // Shows the latest finished cycle.
    void reset() { *this = Pacer{}; }

    // Once per frame, before the solver runs. `way`: how far the picture should go in it at the pace the user wants, in cycles.
    void begin(double dt, double way);
    // Whether the picture needs the cycle that has just been finished in this frame.
    bool wantsCycle() const { return clock_ + advance_ >= 1.0 - (bound_ ? kSlack : 0.0); }
    void handOver();
    // After the solver ran. `progress`: finished share of the cycle it works on. `made`: cycles of
    // progress in this frame, for which `load` of the frame's budget was spent. `limited`: the
    // budget is what stopped the solver.
    void end(double progress, double made, double load, bool limited);
    // From here on a cycle is another amount of work.
    void newWork() { capacity_ = -1; }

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

// When the cycles of a run ended. They are not equally long: where matter is torn or squeezed, one can last three times as
// long as the next. How long one was is known when its results are back, a frame or two after it was finished. Until then it
// counts as long as `guess`.
class CycleEnds {
public:
    // A run begins at this time, or goes on from there. Before its first cycle time stands still.
    void reset(double time) { known_ = {{0, time}}; }
    // When the next ones will end, where that is known before.
    void plan(double end) { known_.push_back({known_.back().cycle + 1, end}); }
    // What the results say about the last finished cycle.
    void learn(double cycle, double end, double length);
    // The time after so many cycles.
    double time(double cycles, double guess) const;
    // How many cycles the picture passes from there on in so much time.
    double way(double cycles, double time, double guess) const;

private:
    struct End { double cycle, time; };
    std::vector<End> known_{{0, 0}};  // the latest, oldest first
};

}  // namespace theia

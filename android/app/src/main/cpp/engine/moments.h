// Which refresh of the display each picture is meant for. Pure logic.
//
// Pictures are begun at an even beat, but are ready sooner or later. So each appears as long after its begin as the one
// before did. When it would not be ready by then, it is later, and so are those after it, until there has been time to spare
// for a while. What a picture shows goes by the time from the one before to its refresh, so nobody sees more of that than a
// longer or a shorter gap.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>

namespace theia {

// One that Android offers for a picture: when it is, and when the picture has to be ready for it. In seconds.
struct Refresh {
    double at = 0, deadline = 0;
};

class Moments {
public:
    struct Picture {
        double begun = 0;
        double before = 0;    // when the picture before it will be ready, as far as is known
        double ready = 0;     // and when this one
        double period = 0;    // from one begin to the next
        int images = 4;       // of the window
        bool hand = false;    // a finger is on the scene and wants to see it soon
    };
    // When it is to appear. 0 = Android offers no refresh.
    double next(std::span<const Refresh> offers, const Picture& p) {
        gap_ = skip_ = 0;
        if (offers.empty()) {
            reset();
            return 0;
        }
        first_ = offers.front().at;
        step_ = offers.size() > 1 ? (offers.back().at - first_) / double(offers.size() - 1) : 1.0 / 60;  // and so on after the last
        lead_ = first_ - offers.front().deadline;
        const double last = waiting_ > 0 ? appears(shown_, meant_[waiting_ - 1], p.before) : shown_;
        const double after = last > 0 ? last + step_ : first_;  // the display shows one after the other
        const double soonest = std::max(refresh(p.ready + std::min(margin_, 0.5 * p.period)), first_);
        double at = std::max({first_ + std::round((p.begun + delay_ - first_) / step_) * step_, soonest, after});
        // How much sooner it could come. What has been to spare all the time for a while is given up at once.
        const double spare = at - soonest;
        spare_ = std::min(spare_, spare);
        if (spare < kSame) keep(p.begun);
        double sooner = p.begun - since_ > (p.hand ? kSoon : kHold) ? spare_ : 0;
        // The window has an image on display and one in the making. When all others wait for their turn, the GPU has to wait as well.
        const double most = p.begun + (p.images - 2) * p.period + kRoom;
        if (at > most) sooner = std::max(sooner, std::min(at - most + step_, spare));
        if (const double cut = std::floor(sooner / step_ + 0.01) * step_; cut > 0) {
            const double now = std::min(cut, at - after);
            at -= now;
            skip_ = cut - now;
            keep(p.begun);
        }
        if (last > 0) gap_ = at - last;
        delay_ = at - p.begun - skip_;  // the next one begins that much later and still comes right after this one
        if (waiting_ == kMost) done(0, 0);
        meant_[waiting_++] = at;
        return at;
    }
    // The oldest picture that is still under way was ready at `ready`, `late` seconds after what had been expected.
    void done(double ready, double late) {
        if (!waiting_) return;
        const double before = shown_;
        shown_ = appears(shown_, meant_[0], ready);
        std::copy(meant_ + 1, meant_ + waiting_, meant_);
        --waiting_;
        if (late > margin_) margin_ = std::min(late, margin_ + kStep);
        else margin_ = std::max(margin_ + (late - margin_) * std::min((shown_ - before) / kMemory, 0.1), kLeast);
    }
    // The next picture has no moment of its own, so nobody knows when it comes.
    void reset() { waiting_ = 0, shown_ = gap_ = skip_ = 0; }

    // From the picture before to the latest one, 0 = not known.
    double gap() const { return gap_; }
    // For so long there should be no new picture, beyond the usual: too many wait for a display that shows no more than are made.
    double skip() const { return skip_; }
    double delay() const { return delay_; }
    double margin() const { return margin_; }

private:
    void keep(double begun) { since_ = begun, spare_ = kHold; }  // the delay, for a while

    static constexpr double kHold = 3, kSoon = 0.2;  // for so long there has to be a refresh to spare before it is given up
    static constexpr double kRoom = 0.005, kLeast = 0.001, kStep = 0.002, kMemory = 10, kSame = 0.001;
    static constexpr size_t kMost = 4;

    double refresh(double ready) const { return first_ + std::ceil((ready + lead_ - first_) / step_ - 0.01) * step_; }  // that takes it
    double appears(double before, double meant, double ready) const {
        return std::max({refresh(ready), meant, before > 0 ? before + step_ : 0.0});
    }

    double first_ = 0, step_ = 1, lead_ = 0;  // of the refreshes
    double delay_ = 0;       // from the begin of the latest picture to its refresh
    double since_ = 0, spare_ = kHold;  // since when that has been longer than needed, and by how much at least
    double margin_ = 0.003;  // how much later than expected pictures may be ready
    double meant_[kMost]{};  // for the pictures under way, oldest first
    size_t waiting_ = 0;
    double shown_ = 0;       // when the latest one before them came
    double gap_ = 0, skip_ = 0;
};

}  // namespace theia

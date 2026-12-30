// The GPU time that physics takes in each frame, handed out in pieces of its passes. Pure logic.
//
// The pieces are large, and none takes exactly as long as expected. So a frame that stopped where the next piece would not
// fit left the GPU without work for a tenth of the time, and a GPU with pauses also runs slower. Instead there is an account
// of what is ahead of the GPU: every frame fills it up to a small reserve, and starts a piece as long as there is room.
#pragma once
#include <algorithm>
#include <cstdint>

namespace theia {

class Budget {
public:
    // Nanoseconds of work that is still there when the next frame comes. It covers the largest pieces, which miss their
    // time by some milliseconds. Pictures wait for it, and Moments counts on that.
    static constexpr double kReserve = 4e6;

    // `share`: what physics may take in every frame on average.
    void begin(double share) {
        share_ = share;
        room_ = share > 0 ? share + kReserve - ahead_ : 0.0;
        spent_ = 0;
    }
    // This frame alone may take `ns`, whatever was before.
    void once(double ns) {
        ahead_ = 0;
        share_ = room_ = ns;
        spent_ = 0;
    }
    // How many of `count` particles still fit, in pieces of `least`, at `cost` nanoseconds each.
    uint32_t admit(uint32_t count, uint32_t least, double cost) const {
        if (room_ <= 0) return 0;
        const double fits = (room_ - spent_) / std::max(cost, 1e-3);
        if (fits >= count) return count;
        // Every frame with room gets something done, also when it is less than the smallest piece takes.
        const uint32_t pieces = std::max(uint32_t(std::max(fits, 0.0) / least), spent_ <= 0 ? 1u : 0u);
        return std::min(pieces * least, count);
    }
    void spend(double ns) { spent_ += ns; }
    void end() { move(spent_ - share_); }

    // The GPU took this much longer for a frame than it was expected to.
    void correct(double ns) { move(ns); }
    // Somebody has measured what is ahead of it, 0 = nothing. Frames that fill the GPU's time need that: whatever their time
    // stamps do not show would add up here, a tenth of a millisecond at a time, until every picture comes too late.
    void measured(double ns) { ahead_ = std::max(ns, 0.0); }

    bool left() const { return spent_ < room_; }
    bool any() const { return room_ > 0; }
    double spent() const { return spent_; }
    double load() const { return room_ > 0 ? spent_ / room_ : 0.0; }

private:
    static constexpr double kMost = 50e6;  // an estimate that was far off must not stop physics for long
    void move(double ns) { ahead_ = std::clamp(ahead_ + ns, 0.0, kMost); }

    double share_ = 0, room_ = 0, spent_ = 0;
    double ahead_ = 0;  // of the GPU beyond this frame, as far as is known
};

}  // namespace theia

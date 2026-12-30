// Quality governor: turns measured GPU time and device temperature into a frame rate, a solver
// budget per frame and a render resolution. Pure logic, no GPU or clock access.
#pragma once
#include <cstdint>
#include <limits>

namespace theia {

// Values of android.os.PowerManager THERMAL_STATUS_*.
enum ThermalStatus : int { kThermalNone, kThermalLight, kThermalModerate, kThermalSevere, kThermalCritical, kThermalEmergency };

class Governor {
public:
    struct Input {
        double dt = 0;           // seconds since the previous frame
        double drawMs = 0;       // smoothed GPU cost of drawing one frame
        double drawShare = 1;    // share of the cost of one with every dot that goes by its dots
        // How much of the picture is glow, from 0 to 1. Its cost comes with the pixels, and it is blurry by nature. That
        // of planets and balls comes with each of them: a coarse picture would hardly save any.
        float glow = 1;
        bool simulating = false;
        float displayHz = 120;   // the most that the display can
        float refreshHz = 0;     // and how often Android lets it show a new picture now, 0 = not known
        int thermalStatus = 0;
        double share = 1;        // of the GPU time that may be used at all
        bool behind = false;     // physics cannot keep up with the pace asked for
        bool hand = false;       // on the scene: pictures follow it at once, whatever that costs
        // How fast things move over the display, in dots per second.
        double stir = std::numeric_limits<double>::infinity();
        bool stars = false;      // a scene with stars: all of it glows, but their rims and the points of light in the sky are fine
        bool every = false;      // every dot is wanted, whatever that costs in pictures per second
        bool rests = false;      // nothing has moved for a moment
        bool boils = false;      // but the gas of stars does boil, so one picture follows another
        double stillMs = 0;      // what a picture with every dot takes, measured or worked out from `drawMs`, 0 = not known
    };
    struct Plan {
        float targetFps = 60;
        float displayFps = 60;   // what the display is to be asked for, so that it can show them at an even beat
        double solverMs = 8;     // GPU milliseconds per frame for physics
        float renderScale = 1.0f;  // for planets and balls
        float glowScale = 1.0f;    // for everything that is blurry
        float duty = 1;          // share of the GPU time that heat leaves, for pictures and physics
        bool halt = false;       // too hot to simulate at all
        bool full = false;       // physics takes all that pictures leave: the GPU is to have no pauses
        bool still = false;      // the picture gets every dot. What moves is drawn as finely as the GPU manages in time
        bool dozes = false;      // gas boils and nothing else goes on, so pictures are few
    };

    const Plan& update(const Input& in);
    const Plan& plan() const { return plan_; }

    static constexpr float kScales[] = {0.36f, 0.45f, 0.55f, 0.68f, 0.84f, 1.0f};  // of the display's resolution
    static constexpr double kWait = 4, kWaitMost = 60;  // seconds
    static constexpr int kSharp = 4;  // the coarsest of them for planets and balls
    static constexpr int kSoft = 1;   // and for a scene with stars

private:
    Plan plan_;
    int scale_ = 5;
    double heavy_ = 0, light_ = 0;  // seconds for which pictures took too long / the next finer ones would not
    double most_ = 0;               // milliseconds of the slowest picture in that time
    double need_ = 30;              // pictures per second that what moves needs to look even
    double sinceChange_ = 0;
    double sinceFiner_ = 1e9;       // seconds since they last got finer
    bool grown_ = false;            // that was their last change
    double wait_ = kWait;           // before they may again: longer each time that did not last
    float rate_ = 60;    // pictures per second that leave physics its share
    double fewer_ = 0;   // seconds for which fewer would have done
    bool calm_ = false;  // physics lags behind and things move so slowly that few pictures do
    bool slow_ = false;  // has been too slow for every dot of gas that boils, until something moves
};

}  // namespace theia

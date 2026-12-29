// Standing on Earth: an eye just above the rock that turns its head, walks, and rides with what it stands on.
#pragma once
#include "core/math.h"

namespace theia {

class GroundView {
public:
    static constexpr double kMinHalfFov = 6.0 * kPi / 180, kMaxHalfFov = 48.0 * kPi / 180;

    struct Eye {
        Vec3d pos, right, up, forward;
        double halfFov = 0;  // across the smaller free dimension
    };

    // Takes a place on Earth, given as the way there from the center, and faces along `ahead`.
    void stand(const Vec3d& place, const Vec3d& ahead);
    // Keeps something in sight, given from Earth's center, until the viewer looks elsewhere.
    void watch(const Vec3d& what);
    void watchNothing();  // back to the horizon
    void look(double yaw, double pitch);  // radians
    void walk(double right, double ahead);  // radians along the ground
    void zoom(double factor);             // > 1 moves closer
    void fling(double yaw, double pitch); // radians per second

    // What the GPU found under the feet: how far the rock reaches from the center, and its velocity against Earth's.
    void setGround(double height, const Vec3d& velocity);
    // The rock carries the eye along for as much of the run as passed since the last picture, in either direction.
    void ride(double time);
    void setCenter(const Vec3d& c) { center_ = c; }
    void setEyeHeight(double h) { eyeHeight_ = h; }

    void update(double dt);
    bool settled() const;
    Eye eye() const;
    const Vec3d& place() const { return up_; }
    double height() const { return height_; }
    double buried() const { return std::max(goalHeight_ - height_ - eyeHeight_, 0.0); }  // how much rock lies over the eye right now

private:
    void turnTo(const Vec3d& up);
    Vec3d center_{}, up_{0, 0, 1}, ahead_{1, 0, 0}, velocity_{};
    double height_ = 1, goalHeight_ = 1, eyeHeight_ = 0.05;
    double yaw_ = 0, pitch_ = 0, goalYaw_ = 0, goalPitch_ = 0;  // to the left of `ahead_`, above the horizontal
    double halfFov_ = kStartHalfFov, goalHalfFov_ = kStartHalfFov;
    double flingYaw_ = 0, flingPitch_ = 0;
    bool watching_ = true;
    static constexpr double kStartHalfFov = 32.0 * kPi / 180;
};

}  // namespace theia

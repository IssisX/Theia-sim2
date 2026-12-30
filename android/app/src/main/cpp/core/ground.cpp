#include "core/ground.h"

namespace theia {
namespace {
constexpr double kMaxPitch = 88.0 * kPi / 180, kMinPitch = -70.0 * kPi / 180;
}  // namespace

void GroundView::stand(const Vec3d& place, const Vec3d& ahead) {
    up_ = normalize(place);
    ahead_ = ahead - up_ * dot(ahead, up_);
    if (length(ahead_) < 1e-6) ahead_ = cross(up_, std::abs(up_.z) < 0.9 ? Vec3d{0, 0, 1} : Vec3d{1, 0, 0});
    ahead_ = normalize(ahead_);
    yaw_ = goalYaw_ = pitch_ = goalPitch_ = flingYaw_ = flingPitch_ = 0;
    halfFov_ = goalHalfFov_ = kStartHalfFov;
    velocity_ = {};
    watching_ = true;
    amongStars_ = false;
}

void GroundView::standAmongStars(const Vec3d& up, const Vec3d& ahead) {
    stand(up, ahead);
    amongStars_ = true;
    height_ = goalHeight_ = eyeHeight_ = 0;
    halfFov_ = goalHalfFov_ = kStarsHalfFov;
    goalUp_ = up_;
    goalAhead_ = ahead_;
}

void GroundView::turn(const Vec3d& up, const Vec3d& ahead) {
    goalUp_ = up;
    goalAhead_ = ahead;
}

void GroundView::watch(const Vec3d& what) {
    if (!watching_) return;
    const Vec3d to = what - up_ * (height_ + eyeHeight_);
    const double up = dot(to, up_), ahead = dot(to, ahead_), left = dot(to, cross(up_, ahead_));
    const double flat = std::hypot(ahead, left);
    // Right overhead there is no direction to face.
    if (flat > 0.05 * length(to)) {
        const double yaw = std::atan2(left, ahead);
        goalYaw_ = yaw + 2 * kPi * std::round((goalYaw_ - yaw) / (2 * kPi));
    }
    // It sits in the upper part of the picture, so that the ground stays in the lower one.
    goalPitch_ = std::clamp(std::atan2(up, flat) - 0.5 * goalHalfFov_, -0.35, kMaxPitch);
}

void GroundView::watchNothing() {
    if (watching_) goalPitch_ = 0.1;
}

void GroundView::look(double yaw, double pitch) {
    watching_ = false;
    flingYaw_ = flingPitch_ = 0;
    goalYaw_ += yaw;
    goalPitch_ = std::clamp(goalPitch_ + pitch, kMinPitch, kMaxPitch);
}

void GroundView::fling(double yaw, double pitch) {
    flingYaw_ = std::clamp(yaw, -4.0, 4.0);
    flingPitch_ = std::clamp(pitch, -3.0, 3.0);
}

void GroundView::zoom(double factor) {
    const double t = std::tan(goalHalfFov_) / std::max(factor, 0.05);
    goalHalfFov_ = std::clamp(std::atan(t), kMinHalfFov, kMaxHalfFov);
}

// Moves to another place without turning around: what was ahead stays ahead.
void GroundView::turnTo(const Vec3d& to) {
    const Vec3d up = normalize(to);
    const Vec3d axis = cross(up_, up);
    const double c = dot(up_, up);
    if (c > -0.999) ahead_ = ahead_ + cross(axis, ahead_) + cross(axis, cross(axis, ahead_)) / (1 + c);
    up_ = up;
    ahead_ = normalize(ahead_ - up_ * dot(ahead_, up_));
}

void GroundView::walk(double right, double ahead) {
    const Vec3d left = cross(up_, ahead_);
    const Vec3d way = ahead_ * std::cos(yaw_) + left * std::sin(yaw_);
    turnTo(up_ + way * std::clamp(ahead, -0.5, 0.5) + cross(way, up_) * std::clamp(right, -0.5, 0.5));
}

void GroundView::setGround(double height, const Vec3d& velocity) {
    goalHeight_ = height;
    velocity_ += (velocity - velocity_) * 0.5;  // a few particles are a rough sample
}

void GroundView::ride(double time) {
    const Vec3d along = velocity_ - up_ * dot(velocity_, up_);
    const Vec3d step = along * (time / std::max(height_, 0.1));
    if (length(step) > 0) turnTo(up_ + step * std::min(1.0, 0.3 / length(step)));
}

void GroundView::update(double dt) {
    dt = std::clamp(dt, 0.0, 0.1);
    goalYaw_ += flingYaw_ * dt;
    goalPitch_ = std::clamp(goalPitch_ + flingPitch_ * dt, kMinPitch, kMaxPitch);
    const double decay = std::exp(-dt * 4.0);
    flingYaw_ *= decay;
    flingPitch_ *= decay;
    if (std::abs(flingYaw_) + std::abs(flingPitch_) < 0.01) flingYaw_ = flingPitch_ = 0;
    const double k = 1.0 - std::exp(-dt * (watching_ ? 4.0 : 13.0));
    yaw_ += (goalYaw_ - yaw_) * k;
    pitch_ += (goalPitch_ - pitch_) * k;
    halfFov_ += (goalHalfFov_ - halfFov_) * (1.0 - std::exp(-dt * 13.0));
    if (amongStars_) {
        const double turned = 1.0 - std::exp(-dt * 6.0);
        const Vec3d to = lerp(ahead_, goalAhead_, turned);  // both never lie so far apart that there is no way between them
        turnTo(lerp(up_, goalUp_, turned));
        ahead_ = normalize(to - up_ * dot(to, up_));
        return;
    }
    // Up quickly, before the rock is over the eye, and down gently.
    height_ += (goalHeight_ - height_) * (1.0 - std::exp(-dt * (goalHeight_ > height_ ? 9.0 : 3.0)));
}

bool GroundView::settled() const {
    return flingYaw_ == 0 && flingPitch_ == 0 && std::abs(goalYaw_ - yaw_) < 5e-4 && std::abs(goalPitch_ - pitch_) < 5e-4 &&
           std::abs(goalHalfFov_ - halfFov_) < 5e-4 && std::abs(goalHeight_ - height_) < 2e-4 &&
           (!amongStars_ || length(goalUp_ - up_) + length(goalAhead_ - ahead_) < 2e-5);
}

GroundView::Eye GroundView::eye() const {
    const Vec3d left = cross(up_, ahead_);
    const Vec3d way = ahead_ * std::cos(yaw_) + left * std::sin(yaw_);
    Eye e;
    e.pos = center_ + up_ * (height_ + eyeHeight_);
    e.forward = way * std::cos(pitch_) + up_ * std::sin(pitch_);
    e.right = cross(way, up_);
    e.up = cross(e.right, e.forward);
    e.halfFov = halfFov_;
    return e;
}

}  // namespace theia

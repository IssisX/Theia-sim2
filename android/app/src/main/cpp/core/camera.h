// Damped orbit camera, z up.
#pragma once
#include "core/math.h"

namespace theia {

struct CameraPose {
    Vec3d target{};
    double distance = 8;
    double yaw = -1.1;    // radians, azimuth of the eye about the target
    double pitch = 0.45;  // radians above the orbital plane
};

struct CameraMatrices {
    Mat4 view, viewProj;
    Vec3f eye, right, up, forward;
    float projScale = 1, aspect = 1;
    float offsetX = 0, offsetY = 0;  // principal point in NDC
    float width = 1, height = 1;     // display pixels

    // Display-pixel position and view depth of a world point; false when behind the eye.
    bool project(const Vec3f& world, float& x, float& y, float& depth) const;
    Vec3f rayThrough(float px, float py) const;
    // World size of one display pixel at a view depth.
    float pixelSize(float depth) const { return 2.0f * depth / (projScale * height); }
};

class Camera {
public:
    static constexpr double kMinDistance = 0.6, kMaxDistance = 320.0;

    void setViewport(float width, float height) { width_ = width; height_ = height; }
    // Part of the viewport hidden under interface panels, in pixels; the scene centers in the rest.
    void setInsets(float left, float top, float right, float bottom);

    void orbit(float dx, float dy);           // display pixels
    void pan(float dx, float dy);
    void zoom(float factor);                  // > 1 moves closer
    void fling(float vx, float vy);           // pixels per second
    void stop() { flingYaw_ = flingPitch_ = 0; }

    void jumpTo(const CameraPose& p) { goal_ = pose_ = p; stop(); }
    void moveTo(const CameraPose& p);
    void setGoalTarget(const Vec3d& t) { goal_.target = t; }
    void setGoalDistance(double d) { goal_.distance = std::clamp(d, kMinDistance, kMaxDistance); }
    // Moves the target together with a body the camera follows.
    void carry(const Vec3d& delta) { goal_.target += delta; pose_.target += delta; }

    void update(double dt);
    bool settled() const;
    const CameraPose& pose() const { return pose_; }
    const CameraPose& goal() const { return goal_; }
    CameraMatrices matrices() const;

    // Distance at which a sphere of `radius` fills `fill` of the smaller viewport dimension.
    double framingDistance(double radius, double fill = 0.86) const;

private:
    double projScale() const;
    CameraPose pose_, goal_;
    double flingYaw_ = 0, flingPitch_ = 0;
    float width_ = 1, height_ = 1;
    float insetL_ = 0, insetT_ = 0, insetR_ = 0, insetB_ = 0;
    float shownX_ = 0, shownY_ = 0;  // eased principal point
};

}  // namespace theia

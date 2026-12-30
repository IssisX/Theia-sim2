// Damped camera, z up: in orbit around a target, or standing on Earth.
#pragma once
#include <array>
#include <span>
#include <vector>

#include "core/ground.h"
#include "core/math.h"
#include "shared/gpu_types.h"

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
    float nearest = 0.05f;           // no line is drawn closer to the eye, by view depth
    // Interface panels leave this part free, except for one that covers its top left corner, and for the names of the
    // pages in its top right corner, which reach left and down to a point.
    float freeL = 0, freeT = 0, freeR = 1, freeB = 1;
    float cornerX = 0, cornerY = 0, namesX = 0, namesY = 0;

    // Black holes that bend the light, and their horizons. A point is then where it is seen: see seenAt() in lens.glsl.
    std::array<Vec4f, MAX_HOLES> holes{};
    // Planets beside stars are painted dot by dot, by where the light of each has been at their depth: pastGlobe() in lens.glsl. Where
    // more than one hole bends it, that is not quite where seenAt() has them. So a planet is seen so far `aside` from there that it
    // is where the picture has it. What is within `full` of it goes along, what is `reach` away or farther stays.
    struct Planet { Vec3f at, aside; float full, reach; };
    std::array<Planet, MAX_POINTS> planets{};
    uint32_t planetCount = 0;
    void sitOn(std::span<const Vec4f> bodies);  // w: 1 = a planet

    // Display-pixel position and view depth of a world point; false when behind the eye.
    bool project(const Vec3f& world, float& x, float& y, float& depth) const { return onDisplay(seenAt(world), x, y, depth); }
    Vec3f rayThrough(float px, float py) const;
    // `swallowed`: whether the light from there gets into a black hole instead. `of`: what it is a part of, as a ring is of what is in
    // its middle. It goes aside as that does, see Planet.
    Vec3f seenAt(Vec3f p, bool* swallowed = nullptr) const { return seenAt(p, swallowed, p); }
    Vec3f seenAt(Vec3f p, bool* swallowed, const Vec3f& of) const;
    // The same as project() for a point that is already where it is seen.
    bool onDisplay(const Vec3f& seen, float& x, float& y, float& depth) const;
    // World size of one display pixel at a view depth.
    float pixelSize(float depth) const { return 2.0f * depth / (projScale * height); }
};

class Camera {
public:
    static constexpr double kMinDistance = 0.6, kMaxDistance = 320.0;

    void setViewport(float width, float height);
    // Pixels of the viewport under interface panels: along each edge, and how far one in the top left corner reaches. The
    // scene is framed in the largest circle that they and the names of the pages in the top right corner leave free.
    void setInsets(float left, float top, float right, float bottom, float cornerX = 0, float cornerY = 0);
    void setNames(float left, float bottom);

    void orbit(float dx, float dy);           // display pixels
    void pan(float dx, float dy);
    void zoom(float factor);                  // > 1 moves closer
    void fling(float vx, float vy);           // pixels per second
    void stop() {
        flingYaw_ = flingPitch_ = 0;
        if (grounded_) ground_.fling(0, 0);
    }

    // On the ground the same gestures look around, walk and change the angle of view. The way there and back is a flight
    // around Earth, not through it.
    void land(const Vec3d& place, const Vec3d& ahead);
    void landAmongStars(const Vec3d& up, const Vec3d& ahead);  // the way there is a flight into their galaxy
    void leaveGround();
    void cutFromGround() { leaveGround(), flight_ = 0; }  // without the flight
    bool grounded() const { return grounded_; }
    double flight() const { return flight_ * flight_ * (3 - 2 * flight_); }  // 0 = in orbit .. 1 = on the ground
    GroundView& ground() { return ground_; }
    const GroundView& ground() const { return ground_; }
    void setPlanet(const Vec3d& center);
    // Black holes that bend light, and all bodies beside them, see sitOn().
    void setHoles(const std::array<Vec4f, MAX_HOLES>& holes, std::vector<Vec4f> bodies = {}) { holes_ = holes, bodies_ = std::move(bodies); }

    void jumpTo(const CameraPose& p) { goal_ = pose_ = p; shown_ = frame_; stop(); }
    void moveTo(const CameraPose& p);
    void hold() { goal_ = pose_; stop(); }
    void setGoalTarget(const Vec3d& t) { goal_.target = t; }
    void setGoalDistance(double d) { goal_.distance = std::clamp(d, least_, most_); }
    void setMost(double distance) { most_ = distance; }  // how far it may go
    void setLeast(double distance) { least_ = distance; }  // and how near
    // Moves the target together with a body the camera follows, and the eye as many times as far from it.
    void carry(const Vec3d& delta, double farther = 1) {
        goal_.target += delta;
        pose_.target += delta;
        pose_.distance = std::clamp(pose_.distance * farther, std::min(least_, pose_.distance), most_);
    }

    void update(double dt);
    bool settled() const;
    const CameraPose& pose() const { return pose_; }
    const CameraPose& goal() const { return goal_; }
    CameraMatrices matrices() const;

    // Distance at which a sphere of `radius` fills `fill` of the smaller viewport dimension.
    double framingDistance(double radius, double fill = 0.86) const;

private:
    void findFrame();
    GroundView::Eye orbitEye() const;
    GroundView::Eye presentEye() const;
    CameraPose pose_, goal_;
    double least_ = kMinDistance, most_ = kMaxDistance;
    bool far_ = false;  // on its way to where all is far smaller or larger
    double flingYaw_ = 0, flingPitch_ = 0;
    GroundView ground_;
    Vec3d planet_{};
    std::array<Vec4f, MAX_HOLES> holes_{};
    std::vector<Vec4f> bodies_;
    bool grounded_ = false;
    double flight_ = 0;  // 0 = in orbit .. 1 = on the ground
    float width_ = 1, height_ = 1;
    float insetL_ = 0, insetT_ = 0, insetR_ = 0, insetB_ = 0, cornerX_ = 0, cornerY_ = 0;
    float namesX_ = 0, namesY_ = 0;
    // The circle the scene is framed in: center in NDC, diameter over the viewport height.
    struct Frame { float x = 0, y = 0, size = 0; } frame_, shown_;
};

}  // namespace theia

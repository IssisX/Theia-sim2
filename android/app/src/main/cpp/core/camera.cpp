#include "core/camera.h"

namespace theia {
namespace {
constexpr double kHalfFov = 17.0 * kPi / 180.0;  // half angle across the smaller free dimension
constexpr double kMaxPitch = 89.5 * kPi / 180.0;
}  // namespace

bool CameraMatrices::project(const Vec3f& w, float& x, float& y, float& depth) const {
    const Vec4f c = viewProj * Vec4f{w.x, w.y, w.z, 1};
    depth = c.w;
    if (c.w < 1e-3f) return false;
    x = (c.x / c.w * 0.5f + 0.5f) * width;
    y = (c.y / c.w * 0.5f + 0.5f) * height;
    return true;
}

Vec3f CameraMatrices::rayThrough(float px, float py) const {
    const float nx = px / width * 2 - 1 - offsetX, ny = py / height * 2 - 1 - offsetY;
    return normalize(forward + right * (nx * aspect / projScale) - up * (ny / projScale));
}

void Camera::setInsets(float l, float t, float r, float b) {
    insetL_ = l;
    insetT_ = t;
    insetR_ = r;
    insetB_ = b;
}

double Camera::projScale() const {
    const double fw = std::max(1.0f, width_ - insetL_ - insetR_), fh = std::max(1.0f, height_ - insetT_ - insetB_);
    return std::min(fw, fh) / height_ / std::tan(kHalfFov);
}

double Camera::framingDistance(double radius, double fill) const { return radius / (fill * std::sin(kHalfFov)); }

void Camera::orbit(float dx, float dy) {
    const double s = 3.6 / std::min(width_, height_);
    stop();
    goal_.yaw -= dx * s;
    goal_.pitch = std::clamp(goal_.pitch + dy * s, -kMaxPitch, kMaxPitch);
}

void Camera::fling(float vx, float vy) {
    const double s = 3.6 / std::min(width_, height_);
    flingYaw_ = std::clamp(-vx * s, -6.0, 6.0);
    flingPitch_ = std::clamp(vy * s, -4.0, 4.0);
}

void Camera::pan(float dx, float dy) {
    const CameraMatrices m = matrices();
    const double s = m.pixelSize(float(pose_.distance));
    goal_.target += (toDouble(m.right) * -dx + toDouble(m.up) * dy) * s;
}

void Camera::zoom(float factor) {
    goal_.distance = std::clamp(goal_.distance / std::max(factor, 0.05f), kMinDistance, kMaxDistance);
}

void Camera::moveTo(const CameraPose& p) {
    stop();
    goal_ = p;
    // Take the short way around.
    const double turns = std::round((pose_.yaw - goal_.yaw) / (2 * kPi));
    goal_.yaw += turns * 2 * kPi;
}

void Camera::update(double dt) {
    dt = std::clamp(dt, 0.0, 0.1);
    goal_.yaw += flingYaw_ * dt;
    goal_.pitch = std::clamp(goal_.pitch + flingPitch_ * dt, -kMaxPitch, kMaxPitch);
    const double decay = std::exp(-dt * 4.0);
    flingYaw_ *= decay;
    flingPitch_ *= decay;
    if (std::abs(flingYaw_) + std::abs(flingPitch_) < 0.01) stop();

    const double k = 1.0 - std::exp(-dt * 13.0);
    pose_.target = lerp(pose_.target, goal_.target, k);
    pose_.yaw += (goal_.yaw - pose_.yaw) * k;
    pose_.pitch += (goal_.pitch - pose_.pitch) * k;
    pose_.distance *= std::pow(goal_.distance / pose_.distance, k);
    const float gx = (insetL_ - insetR_) / width_, gy = (insetT_ - insetB_) / height_;
    shownX_ += (gx - shownX_) * float(k);
    shownY_ += (gy - shownY_) * float(k);
}

bool Camera::settled() const {
    const float gx = (insetL_ - insetR_) / width_, gy = (insetT_ - insetB_) / height_;
    return flingYaw_ == 0 && flingPitch_ == 0 && length(goal_.target - pose_.target) < 2e-4 * pose_.distance &&
           std::abs(goal_.yaw - pose_.yaw) < 2e-4 && std::abs(goal_.pitch - pose_.pitch) < 2e-4 &&
           std::abs(std::log(goal_.distance / pose_.distance)) < 2e-4 && std::abs(gx - shownX_) < 5e-4f &&
           std::abs(gy - shownY_) < 5e-4f;
}

CameraMatrices Camera::matrices() const {
    CameraMatrices m;
    const double cp = std::cos(pose_.pitch), sp = std::sin(pose_.pitch);
    const Vec3d back{cp * std::cos(pose_.yaw), cp * std::sin(pose_.yaw), sp};
    const Vec3d right{-std::sin(pose_.yaw), std::cos(pose_.yaw), 0};
    const Vec3d eye = pose_.target + back * pose_.distance;
    m.eye = toFloat(eye);
    m.right = toFloat(right);
    m.up = toFloat(cross(back, right));
    m.forward = toFloat(-back);
    m.width = width_;
    m.height = height_;
    m.aspect = width_ / height_;
    m.projScale = float(projScale());
    m.offsetX = shownX_;
    m.offsetY = shownY_;

    Mat4& v = m.view;
    const Vec3f r = m.right, u = m.up, f = m.forward;
    v.m[0] = r.x; v.m[4] = r.y; v.m[8] = r.z;   v.m[12] = -dot(r, m.eye);
    v.m[1] = u.x; v.m[5] = u.y; v.m[9] = u.z;   v.m[13] = -dot(u, m.eye);
    v.m[2] = f.x; v.m[6] = f.y; v.m[10] = f.z;  v.m[14] = -dot(f, m.eye);
    v.m[15] = 1;
    Mat4 p;  // no depth buffer: z is parked mid-range, w carries view depth
    p.m[0] = m.projScale / m.aspect;
    p.m[8] = m.offsetX;
    p.m[5] = -m.projScale;
    p.m[9] = m.offsetY;
    p.m[10] = 0.5f;
    p.m[11] = 1;
    m.viewProj = p * v;
    return m;
}

}  // namespace theia

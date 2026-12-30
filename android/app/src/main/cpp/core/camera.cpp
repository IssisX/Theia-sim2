#include "core/camera.h"

#include <optional>

namespace theia {
namespace {
constexpr double kHalfFov = 17.0 * kPi / 180.0;  // half angle across the smaller free dimension
constexpr double kMaxPitch = 89.5 * kPi / 180.0;
constexpr double kFlight = 1.3;  // seconds from orbit to the ground
constexpr double kFlightToStars = 3.2;  // and from outside a galaxy to one of its stars
constexpr double kNearStar = 0.25;      // from there on the last of that way is flown evenly
constexpr float kNear = 0.05f, kNearOnGround = 0.012f;
constexpr float kShadow = 2.598f;  // horizons, see lens.glsl

// From 0 at 0 to 1 at 1 without a corner.
float gently(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3 - 2 * x);
}
}  // namespace

// Nothing bends the way to the middle of a hole itself, where its name is.
Vec3f CameraMatrices::seenAt(Vec3f p, bool* swallowed, const Vec3f& of) const {
    if (swallowed) *swallowed = false;
    Vec3f rel = p - eye;
    const float far = std::max(length(rel), 1e-6f);
    rel = rel / far;
    Vec3f seen = rel;
    bool bent = false;
    for (const Vec4f& hole : holes) {
        const float size = hole.w;
        if (size <= 0) continue;
        const Vec3f middle{hole.x, hole.y, hole.z}, to = middle - eye;
        if (length(p - middle) < size) {
            if (swallowed) *swallowed = true;
            continue;
        }
        const float along = dot(to, rel), last = far - along, dist = std::max(length(to), 1e-3f * size);
        Vec3f way = rel * along - to;
        const float straight = length(way), b = std::max(straight, 1e-5f * far), away = std::sqrt(last * last + b * b);
        way = straight > 1e-5f * far ? way / straight : up;
        const Vec3f between = (p - middle) / away + to / dist;
        const float pull = size / far * std::max(0.5f * away * dot(between, between) + 0.5f * b * b * (1 / dist - 1 / away) * gently(far / dist), 0.0f);
        float passes = 0.5f * (b + std::sqrt(b * b + 4 * std::max(along, 0.0f) * pull));
        const float turn = pull / passes * (1 + 0.2125f * std::min(size / passes, 1e3f) * (1 + along / dist) * (1 + last / away)), c = std::cos(turn), s = std::sin(turn);
        passes = b * c + along * s;
        if (swallowed && along > 0 && last > 0 && passes < kShadow * size * std::sqrt(1 - 1 / std::max(dist / size, 1.0001f))) *swallowed = true;
        seen = seen + rel * (c - 1) + way * s;
        bent = true;
    }
    if (!bent) return p;
    seen = eye + normalize(seen) * far;
    if (planetCount == 0) return seen;
    const Planet& near = *std::min_element(planets.begin(), planets.begin() + planetCount, [&](const Planet& a, const Planet& b) { return length(of - a.at) < length(of - b.at); });
    return seen + near.aside * (1 - gently((length(of - near.at) - near.full) / (near.reach - near.full)));
}

// These do what those of the same names in lens.glsl do, see there.
static float bending(float away) {
    const float y = std::min(kShadow / away, 0.9999f);
    return -std::log(1 - y) - y * (0.2302f + y * (0.0637f + y * (0.0292f + 0.0771f * y)));
}

static float twice(float x) {
    x = std::min(x, 1.4f);
    const float y = x * x;
    return x * (2 + y * (0.33333f + y * (0.15f + y * 0.08929f)));
}

static float turned(float here, float ahead, float beside) {
    const float c = std::sqrt(1 - 1 / std::max(here, 1.0001f)), away = here / c, toward = std::abs(ahead), low = beside / std::sqrt(2 + 2 * toward);
    const float half = 0.5f * bending(std::max(away, kShadow * 1.0002f)) - twice(std::sqrt(0.5f) / c) + twice(std::sqrt(0.5f));
    const float turn = twice(low / c) - twice(low) + half * (1 - toward) * (1 - toward) * (1 - toward) * (1 - toward);
    return ahead > 0 ? bending(std::max(away * beside, kShadow * 1.0002f)) - turn : turn;
}

static float pulled(float by, float past, float size, float reach) {
    const float away = std::hypot(past, by), turn = 0.5f * std::min(turned(away / size, past / away, by / away), 1.2f), y = turn * turn;
    const float bow = turn * (15 - y) / (15 - 6 * y), full = 2 * bow / (1 - bow * bow);
    const float mid = past + by * bow, far = std::hypot(mid, by), root = std::hypot(reach - mid, by);
    const float here = mid / far, there = (reach - mid) / root;
    const float both = here * there >= 0 ? here + there : by * by * reach * (2 * mid - reach) / (root * root * far * far * (here - there));
    const float more = std::lerp(size, by * full / std::max(1 + here, 1e-3f), 0.5f + 0.5f * there) / (by * by) * both;
    return more * reach * root / (root + far) + 0.5f * size * (1 / away - 1 / std::hypot(reach - past, by)) * gently(reach / away);
}

void CameraMatrices::sitOn(std::span<const Vec4f> bodies) {
    planetCount = 0;
    if (holes[1].w <= 0) return;  // one hole alone: seenAt() is near enough
    const float size = std::max({holes[0].w, holes[1].w, holes[2].w, holes[3].w});
    std::array<Planet, MAX_POINTS> found{};
    uint32_t count = 0;
    for (const Vec4f& body : bodies) {
        if (body.w <= 0 || count == found.size()) continue;
        const Vec3f p{body.x, body.y, body.z}, rel = p - eye;
        const float far = std::max(length(rel), 1e-6f);
        // From where light that comes in from `look` has been at that depth to the planet. `dark`: it would come out of a hole.
        bool dark = false;
        const auto miss = [&](const Vec3f& look) {
            const float reach = dot(rel, look);
            Vec3f to = rel - look * reach;
            dark = false;
            for (const Vec4f& h : holes) {
                if (h.w <= 0) continue;
                Vec3f hole = Vec3f{h.x, h.y, h.z} - eye;
                const float past = dot(hole, look), here = length(hole) / h.w;
                hole -= look * past;
                const float by = std::max(length(hole), 1e-2f * h.w);
                to -= hole * pulled(by, past, h.w, reach);
                dark |= past > 0 && past < reach && by < kShadow * h.w * std::sqrt(1 - 1 / std::max(here, 1.0001f));
            }
            return to;
        };
        // Newton's way from a direction to one where it is none. Most need one step. There is no way where light gathers.
        const auto find = [&](Vec3f look) -> std::optional<Vec3f> {
            constexpr float kTry = 1e-3f;
            for (int step = 0; step < 8; ++step) {
                const Vec3f to = miss(look), u = normalize(cross(look, std::abs(look.z) < 0.9f ? Vec3f{0, 0, 1} : Vec3f{1, 0, 0})), v = cross(u, look);
                if (length(to) < 1e-4f * far) return dark ? std::nullopt : std::optional(look);
                const Vec3f du = (miss(normalize(look + u * kTry)) - to) / kTry, dv = (miss(normalize(look + v * kTry)) - to) / kTry;
                const float a = dot(du, u), b = dot(dv, u), c = dot(du, v), d = dot(dv, v), all = a * d - b * c, x = dot(to, u), y = dot(to, v);
                if (std::abs(all) < 1e-4f * far * far) return {};
                const Vec3f by = (u * (b * y - d * x) + v * (c * x - a * y)) / all;
                look = normalize(look + by * std::min(1.5f * size / (far * std::max(length(by), 1e-9f)), 1.0f));
            }
            return {};
        };
        const Vec3f first = normalize(seenAt(p) - eye), u = normalize(cross(first, up)), v = cross(u, first);
        std::optional<Vec3f> look = find(first);
        // Behind two holes it may not be seen between them any more. Then it is a bit further out.
        for (int turn = look ? 8 : 0; turn < 8; ++turn) {
            const float angle = float(turn) * float(kPi) / 4;
            const std::optional<Vec3f> other = find(normalize(first + (u * std::cos(angle) + v * std::sin(angle)) * (4 * size / far)));
            if (other && (!look || length(*other - first) < length(*look - first))) look = other;
        }
        Planet& one = found[count++];
        one = {p, look && length(*look - first) * far < 9 * size ? (*look - first) * far : Vec3f{}, 0, 0};
        // Its way begins there and gets back to its own place soon. No star and no hole beside it moves, however close it is: they are
        // painted where seenAt() has them.
        one.full = 0.008f * far;
        one.reach = one.full + 4 * length(one.aside);
        for (const Vec4f& other : bodies)
            if (other.w <= 0) one.reach = std::min(one.reach, 0.9f * length(p - Vec3f{other.x, other.y, other.z}));
        if (one.reach < 1e-6f * far) one.aside = {}, one.reach = far;  // right in the middle of one
        one.full = std::min(one.full, 0.9f * one.reach);
    }
    planets = found;
    planetCount = count;
}

bool CameraMatrices::onDisplay(const Vec3f& seen, float& x, float& y, float& depth) const {
    const Vec4f c = viewProj * Vec4f{seen.x, seen.y, seen.z, 1};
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

void Camera::setViewport(float width, float height) {
    width_ = width;
    height_ = height;
    findFrame();
}

void Camera::setInsets(float l, float t, float r, float b, float cornerX, float cornerY) {
    insetL_ = l;
    insetT_ = t;
    insetR_ = r;
    insetB_ = b;
    cornerX_ = cornerX;
    cornerY_ = cornerY;
    findFrame();
}

void Camera::setNames(float left, float bottom) {
    namesX_ = left;
    namesY_ = bottom;
    findFrame();
}

// Fits the largest circle between the panels, as close to the middle of the free part as it can be.
void Camera::findFrame() {
    const float left = insetL_, right = std::max(width_ - insetR_, left + 1);
    const float top = insetT_, bottom = std::max(height_ - insetB_, top + 1);
    // How far to the left and to the right it can move at some height, between the two that hang down from the corners.
    const auto range = [&](float y, float radius) {
        const auto beside = [&](float low) {
            const float below = std::max(y - low, 0.0f);
            return below < radius ? std::sqrt(radius * radius - below * below) : -1e9f;
        };
        return std::pair{std::max(left + radius, cornerX_ + beside(cornerY_)),
                         namesY_ > 0 ? std::min(right - radius, namesX_ - beside(namesY_)) : right - radius};
    };
    constexpr float kHair = 0.02f;  // pixels
    const auto fits = [&](float y, float radius) {
        const auto [from, to] = range(y, radius);
        return from <= to + kHair;
    };
    // The lower, the more room.
    float radius = std::min(right - left, bottom - top) / 2;
    if (!fits(bottom - radius, radius)) {
        float low = 0;
        for (int i = 0; i < 20; ++i) {
            const float middle = (low + radius) / 2;
            (fits(bottom - middle, middle) ? low : radius) = middle;
        }
        radius = std::max(low, 1.0f);
    }
    const float middleX = (left + right) / 2, middleY = (top + bottom) / 2;
    float x = right - radius, y = bottom - radius, off = 1e30f;
    const auto look = [&](float at) {
        at = std::clamp(at, top + radius, std::max(bottom - radius, top + radius));
        if (!fits(at, radius)) return;
        const auto [from, to] = range(at, radius);
        const float near = std::clamp(middleX, std::min(from, to), std::max(from, to)), way = std::hypot(near - middleX, at - middleY);
        if (way < off) off = way, x = near, y = at;
    };
    look(middleY);
    for (const auto& [corner, low] : {std::pair{cornerX_ - middleX, cornerY_}, std::pair{middleX - namesX_, namesY_}})  // right under one
        look(low + std::sqrt(std::max(radius * radius - std::pow(std::min(corner, 0.0f), 2.0f), 0.0f)) + kHair);
    for (int i = 0; i <= 64; ++i) look(std::lerp(top + radius, bottom - radius, float(i) / 64));
    frame_ = {x / width_ * 2 - 1, y / height_ * 2 - 1, radius * 2 / height_};
    if (shown_.size <= 0) shown_.size = frame_.size;
}

double Camera::framingDistance(double radius, double fill) const { return radius / (fill * std::sin(kHalfFov)); }

void Camera::orbit(float dx, float dy) {
    const double s = 3.6 / std::min(width_, height_);
    stop();
    if (grounded_) {  // the picture sticks to the finger
        const double turn = 2 * std::tan(ground_.eye().halfFov) / std::max(double(shown_.size) * height_, 1.0);
        ground_.look(dx * turn, dy * turn);
        return;
    }
    goal_.yaw -= dx * s;
    goal_.pitch = std::clamp(goal_.pitch + dy * s, -kMaxPitch, kMaxPitch);
}

void Camera::fling(float vx, float vy) {
    if (grounded_) {
        const double turn = 2 * std::tan(ground_.eye().halfFov) / std::max(double(shown_.size) * height_, 1.0);
        ground_.fling(vx * turn, vy * turn);
        return;
    }
    const double s = 3.6 / std::min(width_, height_);
    flingYaw_ = std::clamp(-vx * s, -6.0, 6.0);
    flingPitch_ = std::clamp(vy * s, -4.0, 4.0);
}

void Camera::pan(float dx, float dy) {
    if (grounded_) {
        const double s = 1.0 / std::min(width_, height_);  // across the screen: an Earth radius
        ground_.walk(-dx * s, dy * s);
        return;
    }
    const CameraMatrices m = matrices();
    const double s = m.pixelSize(float(pose_.distance));
    goal_.target += (toDouble(m.right) * -dx + toDouble(m.up) * dy) * s;
}

void Camera::zoom(float factor) {
    if (grounded_) return ground_.zoom(factor);
    goal_.distance = std::clamp(goal_.distance / std::max(factor, 0.05f), least_, most_);
}

void Camera::moveTo(const CameraPose& p) {
    stop();
    goal_ = p;
    // Take the short way around.
    const double turns = std::round((pose_.yaw - goal_.yaw) / (2 * kPi));
    goal_.yaw += turns * 2 * kPi;
}

void Camera::land(const Vec3d& place, const Vec3d& ahead) {
    stop();
    ground_.stand(place, ahead);
    grounded_ = true;
}

void Camera::landAmongStars(const Vec3d& up, const Vec3d& ahead) {
    stop();
    ground_.standAmongStars(up, ahead);
    grounded_ = true;
}

void Camera::leaveGround() {
    ground_.fling(0, 0);
    grounded_ = false;
}

void Camera::setPlanet(const Vec3d& center) {
    planet_ = center;
    ground_.setCenter(center);
}

void Camera::update(double dt) {
    dt = std::clamp(dt, 0.0, 0.1);
    if (grounded_ || flight_ > 0) ground_.update(dt);
    flight_ = std::clamp(flight_ + (grounded_ ? dt : -dt) / (ground_.amongStars() ? kFlightToStars : kFlight), 0.0, 1.0);
    goal_.yaw += flingYaw_ * dt;
    goal_.pitch = std::clamp(goal_.pitch + flingPitch_ * dt, -kMaxPitch, kMaxPitch);
    const double decay = std::exp(-dt * 4.0);
    flingYaw_ *= decay;
    flingPitch_ *= decay;
    if (std::abs(flingYaw_) + std::abs(flingPitch_) < 0.01) stop();

    double k = 1.0 - std::exp(-dt * 13.0), closer = 1;
    // From a whole scene of stars to one of its planets it is no leap, and that planet stays in the picture on the way.
    const double way = std::abs(std::log(goal_.distance / pose_.distance));
    far_ = far_ ? way > 0.1 : way > 3 && std::min(goal_.distance, pose_.distance) < kMinDistance;
    if (far_) {
        k = std::min(k, 6.0 * dt / way);
        closer = std::min(std::pow(goal_.distance / pose_.distance, k), 1.0);
    }
    pose_.target = lerp(pose_.target, goal_.target, closer < 1 ? 1 - (1 - k) * closer : k);
    pose_.yaw += (goal_.yaw - pose_.yaw) * k;
    pose_.pitch += (goal_.pitch - pose_.pitch) * k;
    pose_.distance *= std::pow(goal_.distance / pose_.distance, k);
    shown_.x += (frame_.x - shown_.x) * float(k);
    shown_.y += (frame_.y - shown_.y) * float(k);
    shown_.size += (frame_.size - shown_.size) * float(k);
}

bool Camera::settled() const {
    if (flight_ != (grounded_ ? 1.0 : 0.0) || (grounded_ && !ground_.settled())) return false;
    return flingYaw_ == 0 && flingPitch_ == 0 && length(goal_.target - pose_.target) < 2e-4 * pose_.distance &&
           std::abs(goal_.yaw - pose_.yaw) < 2e-4 && std::abs(goal_.pitch - pose_.pitch) < 2e-4 &&
           std::abs(std::log(goal_.distance / pose_.distance)) < 2e-4 && std::abs(frame_.x - shown_.x) < 5e-4f &&
           std::abs(frame_.y - shown_.y) < 5e-4f && std::abs(frame_.size - shown_.size) < 5e-4f;
}

GroundView::Eye Camera::orbitEye() const {
    const double cp = std::cos(pose_.pitch), sp = std::sin(pose_.pitch);
    const Vec3d back{cp * std::cos(pose_.yaw), cp * std::sin(pose_.yaw), sp};
    const Vec3d right{-std::sin(pose_.yaw), std::cos(pose_.yaw), 0};
    return {pose_.target + back * pose_.distance, right, cross(back, right), -back, kHalfFov};
}

GroundView::Eye Camera::presentEye() const {
    if (flight_ <= 0) return orbitEye();
    const GroundView::Eye down = ground_.eye();
    if (flight_ >= 1) return down;
    const GroundView::Eye high = orbitEye();
    const double t = flight();
    // Around the planet: the way from its center turns while the distance shrinks.
    const Vec3d from = high.pos - planet_, to = down.pos - planet_;
    const bool stars = ground_.amongStars();
    const double a = std::max(length(from), 1e-6), b = stars ? std::min(kNearStar, a) : std::max(length(to), 1e-6);
    const Vec3d fromWay = from / a, toWay = stars ? fromWay : to / b;
    const double angle = std::acos(std::clamp(dot(fromWay, toWay), -1.0, 1.0));
    Vec3d side = toWay - fromWay * dot(fromWay, toWay);
    if (length(side) < 1e-6) side = high.right;
    const Vec3d way = fromWay * std::cos(angle * t) + normalize(side) * std::sin(angle * t);
    GroundView::Eye e;
    e.pos = planet_ + way * (a * std::pow(b / a, t) - (stars ? b * t : 0.0));
    // Turns about one axis: two nearly opposite views have no straight way between them.
    Vec3d forward = lerp(high.forward, down.forward, t);
    forward = length(forward) > 0.1 ? normalize(forward) : normalize(forward + high.up * 0.2);
    Vec3d right = lerp(high.right, down.right, t);
    right = right - forward * dot(right, forward);
    if (length(right) < 0.05) right = cross(forward, lerp(high.up, down.up, t));
    e.forward = forward;
    e.right = normalize(right);
    e.up = cross(e.right, e.forward);
    e.halfFov = std::lerp(high.halfFov, down.halfFov, t);
    return e;
}

CameraMatrices Camera::matrices() const {
    CameraMatrices m;
    const GroundView::Eye eye = presentEye();
    m.eye = toFloat(eye.pos);
    m.right = toFloat(eye.right);
    m.up = toFloat(eye.up);
    m.forward = toFloat(eye.forward);
    m.holes = holes_;
    m.width = width_;
    m.height = height_;
    m.freeL = insetL_;
    m.freeT = insetT_;
    m.freeR = width_ - insetR_;
    m.freeB = height_ - insetB_;
    m.cornerX = cornerX_;
    m.cornerY = cornerY_;
    m.namesX = namesX_;
    m.namesY = namesY_;
    m.aspect = width_ / height_;
    m.projScale = float(shown_.size / std::tan(eye.halfFov));
    m.offsetX = shown_.x;
    m.offsetY = shown_.y;
    m.nearest = std::lerp(std::clamp(0.1f * float(pose_.distance), 0.002f, kNear), kNearOnGround, float(flight()));  // right beside a planet too lines lead up to the eye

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
    m.sitOn(bodies_);
    return m;
}

}  // namespace theia

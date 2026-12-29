#include "engine/bench.h"

namespace theia {
namespace {

constexpr float kFinger = 28.0f;     // dp around a small body or the tip of an arrow
constexpr float kBeside = 8.0f;      // dp around the disc of a large one
constexpr float kFills = 0.17f;      // of the picture: a finger on a disc wider than that turns the view
constexpr float kRim = 9.0f, kGap = 7.0f;  // dp
constexpr double kLong = 0.4;        // of the way to the host: the arrow of a body that circles it
constexpr double kSnaps = 0.08;      // times the speed of a circle: so near to one or to rest it is meant
constexpr float kEdgeOn = 0.12f;     // slope of a line of sight below which the plane of the orbits is only a line
constexpr double kFar = 3.0;         // camera distances: further off nobody means to put anything

// Where a line of sight meets the level that something lies in, or the picture's own plane through it when that is seen
// edge-on.
std::optional<Vec3d> under(const CameraMatrices& m, float x, float y, const Vec3d& through) {
    const Vec3f ray = m.rayThrough(x, y);
    const Vec3f normal = std::abs(ray.z) > kEdgeOn ? Vec3f{0, 0, 1} : m.forward;
    const float t = dot(toFloat(through) - m.eye, normal) / dot(ray, normal);
    if (!(t > 0) || t > float(kFar) * length(toFloat(through) - m.eye)) return {};
    return toDouble(m.eye + ray * t);
}

}  // namespace

std::optional<Bench::Root> Bench::rootOf(const CameraMatrices& m, float pxPerDp, const Mover& body, double distance) {
    float x, y, depth;
    if (!m.project(toFloat(body.pos), x, y, depth)) return {};
    const double dp = double(m.pixelSize(depth)) * pxPerDp;
    return Root{body.pos, std::max(std::max(body.radius, body.horizon), kRim * dp) + kGap * dp, kLong * distance};
}

std::optional<Bench::Arrow> Bench::arrow(const CameraMatrices& m, float pxPerDp, const ImpactParams& p) const {
    if (!open || chosen < 0 || size_t(chosen) >= p.bodies.size()) return {};
    const std::vector<Mover> bodies = moversOf(p);
    const std::vector<Motion> now = motions(p);
    const Course c = courseOf(bodies, now, size_t(chosen));
    if (c.host < 0) return {};
    const std::optional<Root> root = rootOf(m, pxPerDp, bodies[size_t(chosen)], c.distance);
    if (!root) return {};
    const Motion& motion = now[size_t(chosen)];
    const double fast = length(motion.share);
    const Vec3d way = fast > 1e-3 ? c.real(motion.share) / fast : c.real({0, 1, 0});
    return Arrow{toFloat(root->pos + way * root->gap), toFloat(root->pos + way * (root->gap + root->each * std::min(fast, kFastest))), fast * c.circle, motion.way};
}

bool Bench::down(const CameraMatrices& m, float pxPerDp, const ImpactParams& p, float x, float y) {
    letGo();
    const std::vector<Mover> bodies = moversOf(p);
    // The body whose middle is nearest, of those whose disc the finger is on or beside. The tip of the arrow may be nearer.
    float px, py, depth, nearest = 1e9f, disc = 0;
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (!m.project(toFloat(bodies[i].pos), px, py, depth)) continue;
        const float away = std::hypot(x - px, y - py), radius = float(std::max(bodies[i].radius, bodies[i].horizon)) / m.pixelSize(depth);
        if (away > std::max(kFinger * pxPerDp, radius + kBeside * pxPerDp) || away > nearest) continue;
        nearest = away;
        disc = radius;
        under_ = int(i);
    }
    if (const std::optional<Arrow> a = arrow(m, pxPerDp, p); a && m.project(a->tip, px, py, depth) && std::hypot(x - px, y - py) < std::min(nearest, kFinger * pxPerDp)) {
        under_ = chosen;
        level_ = double(a->tip.z);
        const std::optional<Vec3d> at = under(m, x, y, toDouble(a->tip));
        if (!at) return false;
        offset_ = toDouble(a->tip) - *at;
        held_ = Held::Arrow;
        return true;
    }
    if (under_ < 0 || disc > kFills * std::min(m.width, m.height)) return false;
    const Vec3d& pos = bodies[size_t(under_)].pos;
    const std::optional<Vec3d> at = under(m, x, y, pos);
    if (!at) return false;
    offset_ = pos - *at;
    moved_ = false;
    held_ = Held::Body;
    return true;
}

std::optional<Vec3d> Bench::move(const CameraMatrices& m, float pxPerDp, ImpactParams& p, float x, float y) {
    if (held_ == Held::Nothing || size_t(under_) >= p.bodies.size()) return {};
    chosen = under_;
    const size_t body = size_t(under_);
    const std::vector<Mover> bodies = moversOf(p);
    if (held_ == Held::Body) {
        if (!std::exchange(moved_, true) || p.bodies != told_.bodies) begin(p), place_ = bodies[body].pos;
        // On the level where the finger has found it, whatever it had to get out of the way for since then.
        const std::optional<Vec3d> at = under(m, x, y, place_ + shift_);
        if (!at) return {};
        return again(p, [&](std::vector<Motion>& now) { return putBody(p, body, *at + offset_ - shift_, now); });
    }
    const Course c = courseOf(bodies, motions(p), body);
    const std::optional<Root> root = rootOf(m, pxPerDp, bodies[body], c.distance);
    const std::optional<Vec3d> at = root ? under(m, x, y, {root->pos.x, root->pos.y, level_}) : std::nullopt;
    if (!at) return {};
    const Vec3d way = *at + offset_ - root->pos;
    const double far = length(way), fast = std::clamp((far - root->gap) / root->each, 0.0, kFastest);
    Vec3d share = far > 0 ? c.told(way) * (fast / far) : Vec3d{};
    const Vec3d circle{0, share.y < 0 ? -1.0 : 1.0, 0};
    if (fast < kSnaps) share = {};
    else if (length(share - circle) < kSnaps) share = circle;
    return edit(p, motions(p), [&](std::vector<Motion>& now) {
        throwBody(p, body, share, now);
        return Vec3d{};
    });
}

bool Bench::add(ImpactParams& p, BodyType type) {
    return edit(p, motions(p), [&](std::vector<Motion>& now) { return addBody(p, type, now); });
}

bool Bench::remove(ImpactParams& p) {
    return edit(p, motions(p), [&](std::vector<Motion>& now) { return removeBody(p, size_t(chosen), now); });
}

Vec3d Bench::weigh(ImpactParams& p, float mass) {
    if (weighed_ != chosen || p.bodies != told_.bodies) begin(p);
    weighed_ = chosen;
    return again(p, [&](std::vector<Motion>& now) { return weighBody(p, size_t(chosen), mass, now); });
}

void Bench::setWay(ImpactParams& p, Way way) {
    edit(p, motions(p), [&](std::vector<Motion>& now) {
        theia::setWay(p, size_t(chosen), way, now);
        return true;
    });
}

void Bench::up(bool pressed, bool tapped) {
    if (under_ < 0) taps += tapped;
    else if (pressed) chosen = under_;
    letGo();
}

}  // namespace theia

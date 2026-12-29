#include "engine/scene.h"

#include <cstdio>
#include <optional>
#include <utility>

#include "core/star.h"
#include "core/units.h"

namespace theia {
namespace {

constexpr Color kInk = rgb(0xEAF0F3), kMuted = rgb(0x9FB0BA), kAmber = rgb(0xF4B63F), kCyan = rgb(0x67D6F5),
                kBlue = rgb(0x6FA6FF), kRust = rgb(0xF2794B), kStar = rgb(0xFFD88A), kHole = rgb(0xC3B1FF);

template <class... Args> std::string format(const char* f, Args... args) {
    char buffer[96];
    std::snprintf(buffer, sizeof buffer, f, args...);
    return buffer;
}

// Three digits say enough: "21,500", "1.45 million".
std::string rounded(double v) {
    if (v >= 0.9995e6) return format(v < 9.995e6 ? "%.2f million" : v < 99.95e6 ? "%.1f million" : "%.0f million", v * 1e-6);
    long step = 1;
    while (v / double(step) >= 999.5) step *= 10;
    const long shown = std::lround(v / double(step)) * step;
    return shown < 1000 ? format("%ld", shown) : format("%ld,%03ld", shown / 1000, shown % 1000);
}

std::string speedText(double v, const units::Unit& unit) { return rounded(units::mph(v * unit.length)) + " mph"; }

// `earths`: how to say it in Earth radii.
std::string lengthText(const char* earths, double v, const units::Unit& unit) {
    if (unit.length > 1) return format(v < 9.95 ? "%.1f Sun radii" : "%.0f Sun radii", v);
    return unit.length < 1 ? rounded(v * unit.length / units::kMile) + " mi" : format(earths, v);
}

// Of a body in a scene: stars and black holes in Suns, planets in Earths.
std::string weightText(double earths, ClumpKind kind) {
    const double suns = earths / units::kSunEarths;
    if (kind == ClumpKind::Star || suns >= 0.0995) {
        if (suns >= 0.9995e6) return format(suns < 9.95e6 ? "%.1f million Suns" : "%.0f million Suns", suns * 1e-6);
        return suns >= 99.5 ? rounded(suns) + " Suns" : format(std::abs(suns - 1) < 0.005 ? "1 Sun" : suns < 9.95 ? "%.2f Suns" : "%.0f Suns", suns);
    }
    return earths >= 99.5 ? rounded(earths) + " Earths" : format(std::abs(earths - 1) < 0.005 ? "1 Earth" : "%.2f Earths", earths);
}

std::string massText(const SceneBody& b, const Scene& s) {
    if (s.mixed) return weightText(b.massLunar * units::kLunarMass * s.unit.mass(), b.kind);
    if (s.unit.length < 1) {
        const double share = 100 * b.massLunar * units::kLunarMass * s.unit.mass() / kSmallMass;
        return format(share >= 9.5 ? "%.0f %% of both worlds" : "%.1f %% of both worlds", share);
    }
    return format(b.massLunar >= 0.095 ? "%.2f lunar masses" : "%.3f lunar masses", b.massLunar);
}

Color bodyColor(ClumpKind k) {
    switch (k) {
        case ClumpKind::Earth: return kInk;
        case ClumpKind::Impactor: return kAmber;
        case ClumpKind::MoonSeed: return kCyan;
        case ClumpKind::Escaping: return kBlue;
        case ClumpKind::Planet: return kInk;
        case ClumpKind::Star: return kStar;
        case ClumpKind::Hole: return kHole;
        default: return rgb(0xD5C6B0);
    }
}

SceneBody bodyFrom(const Clump& c, uint32_t slot, uint32_t ordinal) {
    SceneBody b;
    b.id = c.id;
    b.kind = c.kind;
    b.slot = slot;
    b.ordinal = ordinal;
    b.pos = toFloat(c.pos);
    b.vel = toFloat(c.vel);
    b.radius = float(c.radius);
    b.massLunar = c.mass / units::kLunarMass;
    b.distance = c.distance;
    b.orbit = c.orbit;
    return b;
}

void applyOutcome(Scene& s, const Outcome& o) {
    s.planetMass = o.planetMass;
    s.planetRadius = float(o.planetRadius);
    s.roche = float(o.rocheLimit);
    s.extent = float(o.extent);
}

// How far out from a black hole its disc is seen to glow, 0 without one.
float discReach(const Scene& s, const SceneBody& b) {
    for (const SceneHole& h : s.holes)
        if (b.kind == ClumpKind::Hole && h.id == b.id && h.disc.glow > 0) return 0.8f * h.disc.end * h.horizon;
    return 0;
}
// That disc as it is seen: an oval around the hole, in pixels. What of it lies behind the hole is lifted above it.
struct Oval {
    float x = 0, y = 0, wide = 0, high = 0;
    Vec3f along{1, 0, 0};  // its wide axis, in the picture
    // From its middle to its rim, some way.
    float rim(float dx, float dy) const { return 1 / std::hypot((dx * along.x + dy * along.y) / wide, (dy * along.x - dx * along.y) / high); }
};
std::optional<Oval> ovalOf(const CameraMatrices& cam, const Scene& s, const SceneBody& b) {
    Oval o;
    float depth;
    const float reach = discReach(s, b);
    if (reach <= 0 || !cam.project(b.pos, o.x, o.y, depth)) return {};
    for (const SceneHole& h : s.holes) {
        if (h.id != b.id) continue;
        const Vec3f n = h.disc.axis;
        const float facing = std::min(std::abs(dot(n, normalize(b.pos - cam.eye))), 1.0f), flat = facing * reach;
        const float lifted = 0.5f * (flat + std::sqrt(flat * flat + 8 * h.horizon * reach * std::sqrt(1 - facing * facing)));
        const Vec3f across{dot(n, cam.right), -dot(n, cam.up), 0};
        o.wide = reach / cam.pixelSize(depth);
        o.high = std::min(lifted / cam.pixelSize(depth), o.wide);
        if (length(across) > 1e-3f) o.along = normalize(Vec3f{-across.y, across.x, 0});
    }
    return o;
}

struct Box { float x0, y0, x1, y1; };

// Text laid out around what is already there, in the part of the picture no panel covers.
class Tags {
public:
    explicit Tags(DrawList& d) : d_(d), taken_{{0, 0, d.camera().cornerX, d.camera().cornerY}} {
        const CameraMatrices& c = d.camera();
        if (c.namesY > 0) take({c.namesX, 0, c.width, c.namesY});
    }

    // Whether a point is in that part, or at most `margin` pixels outside it.
    bool sees(float x, float y, float marginX, float marginY) const {
        const CameraMatrices& c = d_.camera();
        return x >= c.freeL - marginX && x <= c.freeR + marginX && y >= c.freeT - marginY && y <= c.freeB + marginY;
    }
    // The way a box has to move to lie in it.
    Vec3f inward(const Box& b) const {
        const CameraMatrices& c = d_.camera();
        const float m = d_.dp(4), right = b.y0 < c.namesY ? std::min(c.freeR, c.namesX) : c.freeR;
        return {std::max(c.freeL + m - b.x0, std::min(0.0f, right - m - b.x1)),
                std::max(c.freeT + m - b.y0, std::min(0.0f, c.freeB - m - b.y1)), 0};
    }
    bool fits(const Box& b) const {
        const Vec3f out = inward(b);
        return out.x == 0 && out.y == 0 && std::none_of(taken_.begin(), taken_.end(), [&](const Box& t) {
                   return b.x0 < t.x1 && b.x1 > t.x0 && b.y0 < t.y1 && b.y1 > t.y0;
               });
    }
    void take(const Box& b) { taken_.push_back(b); }
    // A drawn line. What is placed after it stays off it.
    void takeLine(const Vec3f& from, const Vec3f& to) {
        float ax, ay, bx, by, depth;
        if (!d_.camera().project(from, ax, ay, depth) || !d_.camera().project(to, bx, by, depth)) return;
        const float half = d_.dp(4);
        const int n = std::clamp(int(std::hypot(bx - ax, by - ay) / (2 * half)), 1, 64);
        for (int i = 0; i <= n; ++i) {
            const float x = std::lerp(ax, bx, float(i) / float(n)), y = std::lerp(ay, by, float(i) / float(n));
            take({x - half, y - half, x + half, y + half});
        }
    }

    // Tags cover neither bodies nor each other as long as there is room elsewhere.
    void addBody(float x, float y, float r) { bodies_.push_back({x, y, r}); }
    // A row of balls that fill it.
    void addOval(const Oval& o) {
        const float flat = o.wide * o.wide - o.high * o.high;
        for (int i = -4; i <= 4; ++i) {
            const float t = o.wide * float(i) / 4.5f, r = std::abs(t) * o.wide < flat ? o.high * std::sqrt(1 - t * t / flat) : o.wide - std::abs(t);
            addBody(o.x + t * o.along.x, o.y + t * o.along.y, r);
        }
    }
    bool clear(const Box& b) const {
        return fits(b) && std::none_of(bodies_.begin(), bodies_.end(), [&](const Vec3f& c) {
                   return std::hypot(c.x - std::clamp(c.x, b.x0, b.x1), c.y - std::clamp(c.y, b.y0, b.y1)) < c.z;
               });
    }

    // The place a centered text takes.
    Box boxOf(const Vec3f& at, const std::string& s, float size) const {
        const float w = d_.textWidth(s, size) * 0.5f + d_.dp(3), h = d_.dp(size) * 0.62f;
        return {at.x - w, at.y - h, at.x + w, at.y + h};
    }
    void takeText(const Box& b) {
        take(b);
        texts_.push_back(b);
    }
    bool crossesText(float ax, float ay, float bx, float by) const {
        const int n = std::max(int(std::hypot(bx - ax, by - ay) / d_.dp(3)), 1);
        for (int i = 0; i <= n; ++i) {
            const float x = std::lerp(ax, bx, float(i) / float(n)), y = std::lerp(ay, by, float(i) / float(n));
            for (const Box& t : texts_)
                if (x > t.x0 && x < t.x1 && y > t.y0 && y < t.y1) return true;
        }
        return false;
    }
    // The lines from names to their bodies. In a scene with many bodies they are kept apart from each other and from the names.
    struct Leader { float ax, ay, bx, by; };
    void takeLeader(const Leader& l) { leaders_.push_back(l); }
    bool crossesLeader(const Leader& l, const Box& text) const {
        const auto side = [](float ax, float ay, float bx, float by, float x, float y) { return (bx - ax) * (y - ay) - (by - ay) * (x - ax); };
        const auto cross = [&](const Leader& a, const Leader& b) {
            return side(a.ax, a.ay, a.bx, a.by, b.ax, b.ay) * side(a.ax, a.ay, a.bx, a.by, b.bx, b.by) < 0 &&
                   side(b.ax, b.ay, b.bx, b.by, a.ax, a.ay) * side(b.ax, b.ay, b.bx, b.by, a.bx, a.by) < 0;
        };
        const Leader down{text.x0, text.y0, text.x1, text.y1}, up{text.x0, text.y1, text.x1, text.y0};
        return std::any_of(leaders_.begin(), leaders_.end(), [&](const Leader& o) {
            return cross(o, l) || cross(o, down) || cross(o, up) || (o.bx > text.x0 && o.bx < text.x1 && o.by > text.y0 && o.by < text.y1);
        });
    }
    // Whether a line goes right across a body. It may begin at the rim of one, or in front of it.
    bool crossesBody(float ax, float ay, float bx, float by) const {
        const Vec3f from{ax, ay, 0}, way{bx - ax, by - ay, 0};
        return std::any_of(bodies_.begin(), bodies_.end(), [&](const Vec3f& c) {
            const Vec3f to{c.x - ax, c.y - ay, 0};
            const float t = std::clamp(dot(to, way) / std::max(dot(way, way), 1e-6f), 0.0f, 1.0f);
            return c.z > d_.dp(3) && length(from + way * t - Vec3f{c.x, c.y, 0}) < 0.9f * c.z && length(to) >= 0.9f * c.z;
        });
    }
    // Centers the text on the first wish that is free, or free once it is pushed inside, otherwise on the first one. `offBodies`:
    // first it looks for one that covers no body either.
    void put(const std::vector<Vec3f>& wishes, const std::string& s, float size, const Color& c, bool offBodies = false) {
        auto box = [&](const Vec3f& p) { return boxOf(p, s, size); };
        const float w = d_.textWidth(s, size) * 0.5f + d_.dp(3), h = d_.dp(size) * 0.62f;
        Vec3f at = wishes.front();
        if (!sees(at.x, at.y, w, h)) return;
        auto free = std::find_if(wishes.begin(), wishes.end(), [&](const Vec3f& p) { return offBodies ? clear(box(p)) : fits(box(p)); });
        if (offBodies && free == wishes.end()) free = std::find_if(wishes.begin(), wishes.end(), [&](const Vec3f& p) { return fits(box(p)); });
        if (free == wishes.end()) free = std::find_if(wishes.begin(), wishes.end(), [&](const Vec3f& p) { return fits(box(p + inward(box(p)))); });
        if (free != wishes.end()) at = *free;
        at = at + inward(box(at));
        takeText(box(at));
        d_.text(at.x, at.y, s, size, c, Align::Center);
    }
    // A text about a ring, anywhere along it: at the first of 16 places around that is free, or not at all. `memory` keeps it
    // where it was for as long as nothing gets in its way. `below`: a second line.
    template <class Place>
    bool putAround(const Place& place, const std::string& s, float size, const Color& c, uint8_t* memory, const std::string& below = "") {
        auto free = [&](int k, bool bodiesToo) {
            const std::optional<Vec3f> p = place(float(k & 1 ? -(k + 1) / 2 : k / 2) * float(kPi / 8));
            if (!p) return false;
            const Vec3f next = *p + Vec3f{0, d_.dp(13), 0};
            Box b = boxOf(*p, s, size);
            if (!below.empty()) {
                const Box more = boxOf(next, below, size);
                b = {std::min(b.x0, more.x0), b.y0, std::max(b.x1, more.x1), more.y1};
            }
            if (!(bodiesToo ? clear(b) : fits(b))) return false;
            takeText(b);
            d_.text(p->x, p->y, s, size, c, Align::Center);
            if (!below.empty()) d_.text(next.x, next.y, below, size, c, Align::Center);
            if (memory) *memory = uint8_t(k);
            return true;
        };
        if (memory && free(*memory & 15, true)) return true;
        for (bool bodiesToo : {true, false})
            for (int k = 0; k < 16; ++k)
                if (free(k, bodiesToo)) return true;
        return false;
    }

private:
    DrawList& d_;
    std::vector<Box> taken_, texts_;
    std::vector<Leader> leaders_;
    std::vector<Vec3f> bodies_;  // center and radius in pixels
};

// Where the surface of a body in a scene can be at most. What a black hole has drawn out into a ribbon has none left.
double limbOf(const SceneBody& b, const units::Unit& u) {
    constexpr double kPuffed = 1.6;  // times as wide as one that has cooled down
    const double mass = b.massLunar * units::kLunarMass;
    const double whole = b.kind == ClumpKind::Star ? starRadius(mass) : b.kind == ClumpKind::Planet ? planetRadius(mass * u.mass()) / u.length : 1e30;
    return std::min(double(b.radius), kPuffed * whole);
}

// How far from their place the parts of a tag are drawn while it glides there, slower and slower.
std::array<float, 8> glideTo(TagGlide& t, const std::array<float, 8>& goal, bool elsewhere, float seconds) {
    constexpr float kTakes = 0.25f;
    if (!t.before) t.left = 0;
    else if (elsewhere) t.left = kTakes;
    const float rest = t.left > seconds ? 1 - seconds / t.left : 0;
    for (size_t i = 0; i < goal.size(); ++i) {
        if (elsewhere) t.off[i] = t.at[i] - goal[i];
        t.off[i] *= rest * rest;
        t.at[i] = goal[i] + t.off[i];
    }
    t.left = std::max(t.left - seconds, 0.0f);
    t.drawn = true;
    return t.off;
}

// Name tag tied to the body's limb by a short leader. It stays where it was in the previous frame
// for as long as it covers nothing there, so tags do not hop around while bodies pass each other. Where there is no room
// at all a small body goes without.
void label(DrawList& d, Tags& tags, const Scene& s, const SceneBody& b, float awayFrom, bool tracked, uint8_t* memory, TagGlide* glide,
           float seconds) {
    float x, y, depth;
    const CameraMatrices& cam = d.camera();
    if (!cam.project(b.pos, x, y, depth)) return;
    if (!tags.sees(x, y, d.dp(40), d.dp(40))) return;
    const float r = std::min(b.radius / cam.pixelSize(depth), cam.height);
    const Color c = bodyColor(b.kind);
    const std::string name = bodyName(b.kind, b.ordinal, s.unit.length < 1);
    const bool earth = b.kind == ClumpKind::Earth;  // needs no explanation
    const std::string detail = earth ? "" : massText(b, s);
    const float size = 11.0f, small = 9.0f, line = d.dp(8);
    const float w = std::max(d.textWidth(name, size), d.textWidth(detail, small)) + d.dp(12), h = d.dp(earth ? 15 : 27);
    const float outward = x >= awayFrom ? 1.0f : -1.0f;

    // The leader starts on the limb, or outside the corner brackets of a tracked body.
    const float limb = tracked ? r + d.dp(9) : 0.7071f * std::min(r, float(limbOf(b, s.unit)) / cam.pixelSize(depth));
    const std::optional<Oval> disc = ovalOf(cam, s, b);  // of a black hole: there it starts at the rim of that
    // In a scene a tag stays on its side when its body has passed the others, and it moves out while its body swells. A leader
    // that would run back under its own name ends at the edge of that.
    struct Place { float side, ax, ay, ex, ey; };
    const float first = s.mixed ? 1.0f : outward;
    auto place = [&](int k) {
        const float side = k & 1 ? -first : first, up = k & 2 ? 1.0f : -1.0f, reach = d.dp(float(12 + 18 * (k >> 2)));
        const float out = disc ? std::max(limb, 0.7071f * disc->rim(0.7071f * side, 0.7071f * up)) : limb;
        const float ax = x + side * out, ay = y + up * out, on = s.mixed ? std::max(0.7071f * r - out, 0.0f) + reach : reach;
        return Place{side, ax, ay, ax + side * on, ay + up * on};
    };
    auto boxOf = [&](const Place& p) {
        return Box{p.side > 0 ? p.ex : p.ex - w, p.ey - line, p.side > 0 ? p.ex + w : p.ex, p.ey - line + h};
    };
    // Close to the edge a tag is pushed back into view.
    auto pushed = [&](int k) {
        Place p = place(k);
        const Vec3f push = tags.inward(boxOf(p));
        p.ex += push.x;
        p.ey += push.y;
        return p;
    };
    auto back = [&](const Place& p) { return s.mixed && (p.ex - p.ax) * p.side <= 0; };
    auto leader = [&](const Place& p) {
        if (!back(p)) return Tags::Leader{p.ax, p.ay, p.ex, p.ey};
        const Box b = boxOf(p);
        return Tags::Leader{p.ax, p.ay, std::clamp(p.ax, b.x0 + d.dp(8), b.x1 - d.dp(8)), std::clamp(p.ay, b.y0, b.y1)};
    };
    auto free = [&](const Place& p, float room = 0) {
        const Tags::Leader l = leader(p);
        const Box b = boxOf(p);
        return tags.clear({b.x0 - room, b.y0 - room, b.x1 + room, b.y1 + room}) && !tags.crossesText(l.ax, l.ay, l.bx, l.by) &&
               (!s.mixed || (!tags.crossesBody(l.ax, l.ay, l.bx, l.by) && !tags.crossesLeader(l, b)));
    };
    auto cost = [&](int k) {
        const Place at = place(k), in = pushed(k);
        return free(at) ? 0 : free(in) ? 1 : tags.clear(boxOf(at)) || tags.clear(boxOf(in)) ? 2 : tags.fits(boxOf(at)) ? 3 : 4;
    };
    constexpr uint8_t kChosen = 16, kBack = 32;  // in a scene: a place that was free, and not where nobody has looked yet
    int pick = memory ? *memory & 15 : 0, best = s.mixed && !(memory && *memory & kChosen) ? 5 : cost(pick);
    if (best > 1)
        for (int i = 0; i < 16; ++i)
            if (const int k = s.mixed && outward < 0 ? i ^ 1 : i, c = s.mixed && free(pushed(k), d.dp(12)) ? -1 : cost(k); c < best) {
                best = c;
                pick = k;
            }
    // Two names on each other tell less than one.
    if (best > 3 && !tracked && !earth) return;
    const Place p = pushed(pick);
    const Tags::Leader l = leader(p);
    const uint8_t now = uint8_t(s.mixed ? pick | kChosen | (back(p) ? kBack : 0) : pick);
    const bool elsewhere = memory && *memory != now;
    if (memory) *memory = now;
    tags.takeText(boxOf(p));
    tags.takeLeader(l);
    // The two ends of the leader, how long its last piece is, and the text: from where it goes to the right, or 1: to the left.
    const float last = back(p) ? 0 : p.side * d.dp(5), tx = p.ex + p.side * d.dp(9), toLeft = p.side > 0 ? 0.0f : 1.0f;
    std::array<float, 8> off{};
    if (glide) off = glideTo(*glide, {l.ax - x, l.ay - y, l.bx - x, l.by - y, last, tx - x, p.ey - y, toLeft}, elsewhere, seconds);
    const float bx = l.bx + off[2], by = l.by + off[3];
    d.line2d(l.ax + off[0], l.ay + off[1], bx, by, c.withAlpha(0.8f), 1.0f);
    if (last + off[4] != 0) d.line2d(bx, by, bx + (last + off[4]), by, c.withAlpha(0.8f), 1.0f);
    const auto write = [&](const std::string& t, float sizeDp, const Color& color, float below) {
        d.text(tx + off[5] - (toLeft + off[7]) * d.textWidth(t, sizeDp), p.ey + below + off[6], t, sizeDp, color, Align::Left);
    };
    write(name, size, c, 0);
    if (!earth) write(detail, small, kMuted, d.dp(12));
    if (tracked) {
        const float q = r + d.dp(7), t = std::min(d.dp(9), q * 0.6f);
        for (int k = 0; k < 4; ++k) {  // corner brackets
            const float sx = k & 1 ? 1.0f : -1.0f, sy = k & 2 ? 1.0f : -1.0f;
            d.line2d(x + sx * q, y + sy * q, x + sx * (q - t), y + sy * q, c, 1.5f);
            d.line2d(x + sx * q, y + sy * q, x + sx * q, y + sy * (q - t), c, 1.5f);
        }
    }
}

// Only where nothing else is written: what a planet is called matters more, and every tenth number is enough.
void gridNumbers(DrawList& d, Tags& tags, const units::Unit& unit) {
    const Color c = rgb(0x8FA6B2, 0.9f);
    const CameraMatrices& cam = d.camera();
    float x0, y0, x1, y1, depth;
    for (int axis = 0; axis < 2; ++axis) {
        auto at = [axis](float v) { return axis ? Vec3f{0, v, 0} : Vec3f{v, 0, 0}; };
        for (int k = -5; k <= 5; ++k) {
            if (k == 0) continue;
            const float v = float(k) * 10.0f;
            if (!cam.project(at(v), x0, y0, depth) || !cam.project(at(v * 0.8f), x1, y1, depth)) continue;
            const float gap = std::hypot(x1 - x0, y1 - y0);  // on-screen size of two grid units
            const float fade = std::clamp((gap / d.dp(1) - 5.0f) / 8.0f, 0.0f, 1.0f);
            if (fade <= 0.0f || (k % 2 && std::abs(k) != 5 && gap < d.dp(10))) continue;
            const std::string s = (v < 0 ? "^" : "+") + (unit.length < 1 ? lengthText("", std::abs(v), unit) :
                                  format("%d%s", std::abs(int(v)), std::abs(k) != 5 ? "" : unit.length > 1 ? " Sun radii" : " R\x7F"));
            const Box box = tags.boxOf({x0, y0 + d.dp(9), 0}, s, 9.0f);
            if (!tags.fits(box)) continue;
            tags.take(box);
            d.text(x0, y0 + d.dp(9), s, 9.0f, c.withAlpha(fade), Align::Center, 0.6f);
        }
    }
}

// Where a body is between two moments that know its place and its speed.
Vec3f between(const Vec3f& p0, const Vec3f& v0, const Vec3f& p1, const Vec3f& v1, float t, float duration) {
    const float t2 = t * t, t3 = t2 * t;
    return p0 * (2 * t3 - 3 * t2 + 1) + v0 * ((t3 - 2 * t2 + t) * duration) + p1 * (3 * t2 - 2 * t3) + v1 * ((t3 - t2) * duration);
}

// Puts a body where it is between two recorded moments, if both of them know it.
bool settle(SceneBody& body, const Snapshot& a, const Snapshot& b, const Recorder::Bracket& k) {
    const auto match = [&](const Snapshot& x) -> const Clump* {
        for (const Clump& c : x.clumps)
            if (c.id == body.id) return &c;
        return nullptr;
    };
    const Clump *ca = match(a), *cb = match(b);
    if (!ca || !cb) return false;
    const float t = float(k.fraction);
    body.pos = between(toFloat(ca->pos), toFloat(ca->vel), toFloat(cb->pos), toFloat(cb->vel), t, float(k.duration));
    body.vel = lerp(toFloat(ca->vel), toFloat(cb->vel), t);
    return true;
}

void trails(DrawList& d, const ScenePaint& p) {
    constexpr size_t kWindow = 72;
    const Recorder& h = *p.history;
    if (h.size() < 2 || !p.scene.hasEarth()) return;
    const size_t end = h.indexAt(p.scene.time), begin = end + 1 > kWindow ? end + 1 - kWindow : 0;
    const SceneBody& earth = p.scene.earth();
    // Seen from Earth. In a scene nothing stands out like that, so its ways are drawn as they are.
    const bool mixed = p.scene.mixed;
    const Vec3f from0 = mixed ? Vec3f{} : earth.pos, fast0 = mixed ? Vec3f{} : earth.vel;
    // The old end moves on with the time shown, not in jumps from one recorded moment to the next.
    double oldest = h[begin].time;
    if (begin > 0) {
        const double next = end + 1 < h.size() ? h[end + 1].time - h[end].time : h.interval();
        oldest = std::lerp(oldest, h[begin + 1].time, std::clamp((p.scene.time - h[end].time) / next, 0.0, 1.0));
    }
    struct Point { double time; Vec3f pos, vel; };
    std::vector<Point> path;
    int drawn = 0;
    for (const SceneBody& b : p.scene.bodies) {
        if (b.kind == ClumpKind::Earth || (mixed && b.kind == ClumpKind::Clump && p.scene.unit.length <= 1)) continue;
        if (++drawn > 6 + 2 * mixed) break;
        path.clear();
        for (size_t i = begin; i <= end; ++i) {
            const Snapshot& s = h[i];
            for (const Clump& c : s.clumps)
                if (c.id == b.id && s.time < p.scene.time)
                    path.push_back({s.time, toFloat(mixed ? c.pos : c.pos - s.clumps[0].pos), toFloat(mixed ? c.vel : c.vel - s.clumps[0].vel)});
        }
        path.push_back({p.scene.time, b.pos - from0, b.vel - fast0});
        const Color c = bodyColor(b.kind);
        const bool hole = b.kind == ClumpKind::Hole;
        const float hidden = hole ? b.radius : 2 * b.radius;  // so near the body is in the way for good
        // The way of a hole is gone by the time it gets to its glowing disc: how much of it is left at a place.
        const std::optional<Oval> disc = ovalOf(d.camera(), p.scene, b);
        const auto left = [&](const Vec3f& at) {
            float x, y, depth;
            if (!disc || !d.camera().project(from0 + at, x, y, depth)) return 1.0f;
            return std::clamp((1 / disc->rim(x - disc->x, y - disc->y) - 1) / 0.35f, 0.0f, 1.0f);
        };
        const double start = std::max(oldest, path[0].time), span = std::max(p.scene.time - start, 1e-9);
        Vec3f from = path[0].pos;
        float f0 = 0, left0 = left(from);
        bool goesOn = false;
        for (size_t i = 1; i < path.size(); ++i) {
            const Point &a = path[i - 1], &z = path[i];
            const float duration = float(z.time - a.time), speeds = length(a.vel) * length(z.vel);
            const float turn = speeds > 0 ? std::acos(std::clamp(dot(a.vel, z.vel) / speeds, -1.0f, 1.0f)) : 0;
            const int fading = left0 < 1 || left(z.pos) < 1 ? 8 : 1;
            const int pieces = std::clamp(int(std::ceil(turn / 0.03f)), fading, 16);  // corners too flat to be seen
            for (int k = 1; k <= pieces; ++k) {
                const float t = float(k) / float(pieces);
                const Vec3f to = between(a.pos, a.vel, z.pos, z.vel, t, duration);
                // Newest end is widest and brightest.
                const float f1 = float(std::clamp((a.time + double(t) * duration - start) / span, 0.0, 1.0));
                const float left1 = left(to);
                const bool inside = length(from - path.back().pos) < hidden;
                const bool seen = f1 > 0 && left0 + left1 > 0 && !(hole && inside);
                if (seen)
                    d.line(from0 + from, from0 + to, c.withAlpha(0.55f * left0 * f0 * f0), c.withAlpha(0.55f * left1 * f1 * f1),
                           {0.6f + 2.6f * f0, 0.0f, inside ? 1.0f : 0.8f}, goesOn);
                goesOn = seen;
                left0 = left1;
                from = to;
                f0 = f1;
            }
        }
    }
}

// Osculating ellipse of the tracked clump, so the listed elements can be seen.
void orbitEllipse(DrawList& d, const Scene& s, const SceneBody& b) {
    if (&b == &s.earth() || !b.orbit.bound || b.orbit.apoapsis > (s.mixed ? 500.0 : 120.0)) return;
    const Vec3d r = toDouble(b.pos - s.earth().pos), v = toDouble(b.vel - s.earth().vel);
    const double mu = s.planetMass + b.massLunar * units::kLunarMass;
    const Vec3d h = cross(r, v), ev = cross(v, h) / mu - normalize(r);
    const double e = length(ev), a = b.orbit.semiMajor;
    const Vec3d ph = e > 1e-6 ? ev / e : normalize(r), qh = normalize(cross(h, ph));
    std::vector<Vec3f> path;
    for (int i = 0; i <= 144; ++i) {
        const double E = 2.0 * kPi * i / 144.0;
        path.push_back(toFloat(ph * (a * (std::cos(E) - e)) + qh * (a * std::sqrt(std::max(0.0, 1 - e * e)) * std::sin(E))));
    }
    const Color c = bodyColor(b.kind).withAlpha(0.6f);
    d.polyline(path, s.earth().pos, c, c, {1.2f, 7.0f, 0.9f});
}

// Which way a body turns, on the side of its equator that is seen: the longer the arrow, the faster.
void spinArrow(DrawList& d, const BodyState& b) {
    if (b.spin == 0) return;
    const Vec3f center = toFloat(b.pos), toEye = d.camera().eye - center;
    const float facing = std::atan2(toEye.y, toEye.x), way = b.spin > 0 ? 1.0f : -1.0f;
    const float half = std::min(0.35f + 1.1f * float(std::abs(b.spin)), 1.0f), radius = 1.1f * float(b.equator());
    std::vector<Vec3f> path;
    for (int i = 0; i <= 24; ++i) {
        const float a = facing + way * half * (float(i) / 12.0f - 1.0f);
        path.push_back(Vec3f{std::cos(a), std::sin(a), 0} * radius);
    }
    const Vec3f from = center + path[path.size() - 4], to = center + path.back();
    path.resize(path.size() - 3);
    d.polyline(path, center, kAmber.withAlpha(0.15f), kAmber, {2.0f, 0.0f, 0.1f});
    d.arrow(from, to, kAmber, {2.0f, 0.0f, 0.1f});
}

void approach(DrawList& d, Tags& tags, const ScenePaint& p) {
    const Staging& s = *p.staging;
    const Vec3f target = toFloat(s.target.pos), impactor = toFloat(s.impactor.pos);
    const Vec3f right = d.camera().right, up = d.camera().up;
    const TrajectoryPrediction& t = s.approach;
    const Vec3f vel = toFloat(s.impactor.vel - s.target.vel);
    const float speed = length(vel);
    float x, y, depth;

    d.polyline(t.path, target, kAmber.withAlpha(0.95f), (t.hits ? kRust : kBlue).withAlpha(0.95f), {2.0f, 8.0f, 0.35f});
    if (t.hits) {
        const Vec3f contact = target + toFloat(t.contactPos);
        const float radius = float(s.impactor.radius);
        d.circle(contact, right, up, radius, kRust.withAlpha(0.9f), {1.4f, 5.0f, 0.2f});
        // Impact parameter: distance from Earth's center to the line of flight at contact.
        const Vec3f dir = normalize(toFloat(t.contactVel));
        const Vec3f rel = toFloat(t.contactPos);
        const Vec3f foot = target + rel - dir * dot(rel, dir);
        d.line(contact, foot, kMuted.withAlpha(0.7f), kMuted.withAlpha(0.7f), {1.0f, 4.0f, 0.2f});
        const float b = length(foot - target);
        if (b > 0.05f) {
            d.arrow(target, foot, kCyan, {1.8f, 0.0f, 0.1f});
            if (d.camera().project(foot, x, y, depth))
                tags.put({{x, y - d.dp(12), 0}, {x, y + d.dp(14), 0}}, format("b %.2f", double(b) / s.contactDistance), 10.0f, kCyan);
        }
        if (d.camera().project(contact, x, y, depth)) {
            const float px = radius / d.camera().pixelSize(depth) + d.dp(11);
            tags.put({{x, y + px, 0}, {x, y - px, 0}}, format("%.0f` ~ ", t.impactAngleDeg) + speedText(t.impactSpeed, p.scene.unit), 10.0f, kRust);
        }
    } else if (t.path.size() > 2) {
        size_t nearest = 0;
        for (size_t i = 1; i < t.path.size(); ++i)
            if (length(t.path[i]) < length(t.path[nearest])) nearest = i;
        const Vec3f at = target + t.path[nearest];
        d.line(target, at, kBlue, kBlue, {1.2f, 5.0f, 0.2f});
        if (d.camera().project(lerp(target, at, 0.5f), x, y, depth))
            tags.put({{x, y - d.dp(12), 0}, {x, y + d.dp(12), 0}},
                     "misses by " + lengthText("%.1f R\x7F", t.closestApproach - s.contactDistance, p.scene.unit), 10.0f, kBlue);
    }

    spinArrow(d, s.target);
    spinArrow(d, s.impactor);
    if (speed > 1e-4f) {
        const Vec3f dir = vel / speed;
        const Vec3f a = impactor + dir * float(s.impactor.radius), b = a + dir * (0.35f + 0.9f * speed);
        d.arrow(a, b, kAmber, {2.2f, 0.0f, 0.0f});
        if (d.camera().project(b, x, y, depth))
            tags.put({{x, y - d.dp(13), 0}, {x, y + d.dp(13), 0}, {x, y - d.dp(27), 0}, {x, y + d.dp(27), 0}},
                     speedText(speed, p.scene.unit), 10.0f, kAmber);
        tags.takeLine(a, b);
    }
    for (size_t i = 8; i < t.path.size(); i += 8) tags.takeLine(target + t.path[i - 8], target + t.path[i]);
    if (p.aiming) {
        d.circle(impactor, right, up, float(s.impactor.radius) * 1.28f, kAmber.withAlpha(p.pulling ? 1.0f : 0.65f),
                 {p.pulling ? 2.0f : 1.4f, 0.0f, 0.0f});
        if (p.pulling) {
            d.line(impactor, p.sling, kAmber.withAlpha(0.9f), kAmber.withAlpha(0.2f), {2.0f, 6.0f, 0.0f});
            d.circle(p.sling, right, up, 0.10f, kAmber, {1.6f, 0.0f, 0.0f}, 24);
        }
    }
}

const char* wayText(Way w) {
    switch (w) {
        case Way::Falls: return "falls in";
        case Way::Circles: return "circles";
        case Way::Passes: return "flies past";
        case Way::Rests: return "let go";
        default: return "";
    }
}

// What a finger can take hold of in the scene builder: every body has a ring, the chosen one a brighter one and an arrow with
// a knob, which throws it.
void handles(DrawList& d, Tags& tags, const ScenePaint& p) {
    const std::vector<BodyState>& bodies = p.staging->bodies;
    const Vec3f right = d.camera().right, up = d.camera().up;
    float x, y, depth;
    for (size_t i = 0; i < bodies.size(); ++i) {
        const Vec3f at = toFloat(bodies[i].pos);
        if (!d.camera().project(at, x, y, depth)) continue;
        const bool chosen = int(i) == p.chosen;
        const float size = d.camera().pixelSize(depth), ring = std::max(float(bodies[i].radius), d.dp(9) * size) + d.dp(chosen ? 4.0f : 3.0f) * size;
        d.circle(at, right, up, ring, kAmber.withAlpha(chosen ? 1.0f : 0.4f), {chosen ? 2.0f : 1.2f, chosen ? 0.0f : 4.0f, 0.0f}, 48);
    }
    if (!p.arrow) return;
    const Bench::Arrow& a = *p.arrow;
    if (!d.camera().project(a.tip, x, y, depth)) return;
    const float size = d.camera().pixelSize(depth);
    d.line(a.from, a.tip, kAmber.withAlpha(0.7f), kAmber, {2.4f, 0.0f, 0.0f});
    d.circle(a.tip, right, up, d.dp(3) * size, kAmber, {6.0f, 0.0f, 0.0f}, 16);
    d.circle(a.tip, right, up, d.dp(11) * size, kAmber.withAlpha(p.pulling ? 1.0f : 0.6f), {p.pulling ? 2.0f : 1.4f, 0.0f, 0.0f}, 32);
    tags.takeLine(a.from, a.tip);
    const std::string way = wayText(a.way), fast = a.speed > 0 ? speedText(a.speed, p.scene.unit) : "";
    std::vector<Vec3f> wishes;
    for (const float off : {20.0f, 34.0f}) wishes.insert(wishes.end(), {{x, y - d.dp(off), 0}, {x, y + d.dp(off), 0}});
    tags.put(wishes, way.empty() || fast.empty() ? way + fast : way + ", " + fast, 10.5f, kAmber);
}

// Where the bodies of a scene are going to go until two of them meet, and what happens there.
void outlook(DrawList& d, Tags& tags, const ScenePaint& p) {
    const Staging& s = *p.staging;
    const Meeting& m = s.forecast.first;
    // Where a body gets torn, nobody can say how it goes on. A little of the way back shows how it swings around.
    const auto known = [&](const Forecast& f, size_t points) {
        const double share = m.a < 0 ? 1.0 : std::min(1.2 * m.time / std::max(f.duration, 1e-9), 1.0);
        return std::min(points, size_t(std::ceil(share * double(points))));
    };
    const Vec3f right = d.camera().right, up = d.camera().up;
    float x, y, depth;
    if (p.building) handles(d, tags, p);
    for (size_t i = 0; i < s.bodies.size(); ++i) {
        const Color c = bodyColor(s.bodies[i].type == BodyType::Hole ? ClumpKind::Hole : s.bodies[i].type == BodyType::Star ? ClumpKind::Star : ClumpKind::Planet);
        const std::span<const Vec3f> path = std::span(s.forecast.paths[i]).first(known(s.forecast, s.forecast.paths[i].size()));
        d.polyline(path, {}, c.withAlpha(0.95f), c.withAlpha(0.25f), {1.8f, 8.0f, 0.35f});
        for (size_t k = 8; k < path.size(); k += 8) tags.takeLine(path[k - 8], path[k]);
    }
    if (m.a < 0) return;
    const BodyState &a = s.bodies[size_t(m.a)], &b = s.bodies[size_t(m.b)];
    const BodyState* hole = a.type == BodyType::Hole ? &a : b.type == BodyType::Hole ? &b : nullptr;
    const std::string fast = (!hole ? "meet at " : m.touch ? "falls in at " : "passes at ") + speedText(m.speed, p.scene.unit);
    if (hole && s.contactDistance > 0) {
        const Vec3f center = toFloat(hole->pos);
        const float torn = float(s.contactDistance);
        d.circle(center, {1, 0, 0}, {0, 1, 0}, torn, kRust.withAlpha(0.8f), {1.4f, 6.0f, 0.2f}, 96);
        const auto beside = [&](float turn) -> std::optional<Vec3f> {
            const float facing = std::atan2(d.camera().eye.y - center.y, d.camera().eye.x - center.x) + turn;
            if (!d.camera().project(center + Vec3f{std::cos(facing), std::sin(facing), 0} * torn, x, y, depth)) return {};
            return Vec3f{x, y + d.dp(13), 0};
        };
        if (tags.putAround(beside, "TORN INSIDE THIS RING", 9.5f, kRust, nullptr, fast)) return;
    }
    if (!d.camera().project(toFloat(m.at), x, y, depth)) return;
    float beside = d.dp(16);
    if (!hole) {
        const float reach = float(std::min(a.radius, b.radius));
        d.circle(toFloat(m.at), right, up, reach, kRust.withAlpha(0.9f), {1.4f, 5.0f, 0.2f});
        beside = reach / d.camera().pixelSize(depth) + d.dp(11);
    }
    std::vector<Vec3f> wishes;
    for (int k = 0; k < 16; ++k) wishes.push_back({x, y + (k & 1 ? -1.0f : 1.0f) * (beside + d.dp(float(14 * (k >> 1)))), 0});
    for (const BodyState* one : {&a, &b}) {  // or beyond a large star
        float bx, by, bz;
        if (!d.camera().project(toFloat(one->pos), bx, by, bz)) continue;
        const float limb = float(one->radius) / d.camera().pixelSize(bz) + d.dp(11);
        wishes.insert(wishes.end(), {{x, by + limb, 0}, {x, by - limb, 0}});
    }
    tags.put(wishes, fast, 10.0f, kRust, true);
}

}  // namespace

const SceneBody* Scene::find(uint32_t id) const {
    for (const SceneBody& b : bodies)
        if (b.id == id) return &b;
    return nullptr;
}

Sunlight sunlight(const CameraMatrices& m, const Vec3f& contact, float ground, float night, bool still) {
    Vec3f from = normalize(m.right * -0.55f + m.up * 0.62f - m.forward * 0.62f);  // over the viewer's shoulder
    if (still) from = {std::cos(0.32f) * std::cos(0.10f), std::cos(0.32f) * std::sin(0.10f), std::sin(0.32f)};
    if (ground > 0) {  // it stands still in the sky for who stands on Earth
        const Vec3f hit = normalize(contact);
        from = normalize(lerp(from, normalize(cross(Vec3f{0, 0, 1}, hit) * 0.75f + hit * 0.35f + Vec3f{0, 0, 0.55f}), ground));
    }
    if (night > 0 && !still) from = normalize(lerp(from, normalize(m.right * -0.86f + m.up * 0.38f - m.forward * 0.20f), night));
    const Vec3f right = normalize(cross(std::abs(from.z) < 0.9f ? Vec3f{0, 0, 1} : Vec3f{1, 0, 0}, from));
    return {from, right, cross(from, right)};
}

std::string bodyName(ClumpKind kind, uint32_t ordinal, bool small) {
    switch (kind) {
        case ClumpKind::Earth: return small ? "BIG WORLD" : "EARTH";
        case ClumpKind::Impactor: return small ? "LITTLE WORLD" : "THEIA";
        case ClumpKind::MoonSeed: return ordinal > 1 ? "MOON-SEED-" + std::to_string(ordinal) : "MOON-SEED";
        case ClumpKind::Escaping: return "EJECTA-" + std::to_string(ordinal);
        case ClumpKind::Planet: return ordinal == kIsEarth ? "EARTH" : ordinal ? "PLANET " + std::to_string(ordinal) : "PLANET";
        case ClumpKind::Star: return ordinal ? "STAR " + std::to_string(ordinal) : "STAR";
        case ClumpKind::Hole: return ordinal ? "BLACK HOLE " + std::to_string(ordinal) : "BLACK HOLE";
        default: return ordinal ? "CLUMP-" + std::to_string(ordinal) : "DEBRIS";
    }
}

std::vector<uint32_t> bodyOrdinals(const std::vector<Clump>& clumps, const Staging& s) {
    std::vector<uint32_t> out(clumps.size());
    uint32_t next[8] = {};
    for (size_t i = 0; i < clumps.size(); ++i) {
        const BodyState* b = clumps[i].kind >= ClumpKind::Planet ? s.find(clumps[i].id) : nullptr;
        out[i] = b ? b->ordinal : ++next[size_t(clumps[i].kind)];
    }
    // All that is left of a body that was torn apart.
    if (!s.bodies.empty() && next[size_t(ClumpKind::Clump)] == 1) {
        for (size_t i = 0; i < clumps.size(); ++i) if (clumps[i].kind == ClumpKind::Clump) out[i] = 0;
    }
    return out;
}

Scene sceneFromStaging(const Staging& s) {
    Scene out;
    SceneBody earth;
    earth.id = 1;
    earth.kind = ClumpKind::Earth;
    earth.pos = toFloat(s.target.pos);
    earth.radius = float(s.target.radius);
    earth.massLunar = s.target.mass / units::kLunarMass;
    SceneBody theia;
    theia.id = 2;
    theia.kind = ClumpKind::Impactor;
    theia.pos = toFloat(s.impactor.pos);
    theia.radius = float(s.impactor.radius);
    theia.massLunar = s.impactor.mass / units::kLunarMass;
    theia.distance = length(s.impactor.pos - s.target.pos);
    theia.orbit = s.approach.elements;
    out.bodies = {earth, theia};
    out.planetMass = s.target.mass;
    out.planetRadius = earth.radius;
    out.roche = 2.456f * earth.radius * std::cbrt(float(s.target.mass / (4.0 / 3.0 * kPi * std::pow(s.target.radius, 3)) *
                                                        units::kDensityKgM3 / 3300.0));
    return out;
}

Scene sceneFromAnalysis(const std::vector<Clump>& clumps, const Outcome& outcome, double at, double time) {
    Scene s;
    s.time = time;
    applyOutcome(s, outcome);
    const std::vector<uint32_t> ordinals = bodyOrdinals(clumps, {});
    const float dt = float(time - at);
    for (size_t i = 0; i < clumps.size(); ++i) {
        SceneBody b = bodyFrom(clumps[i], uint32_t(i + 1), ordinals[i]);
        Vec3f accel{};
        if (i > 0) {
            const Vec3f r = b.pos - toFloat(clumps[0].pos);
            const float d = std::max(length(r), 0.5f);
            accel = r * (-float(outcome.planetMass) / (d * d * d));
        }
        b.pos += b.vel * dt + accel * (0.5f * dt * dt);
        s.bodies.push_back(b);
    }
    return s;
}

Scene sceneFromRecording(const Recorder& recorder, double time) {
    const Recorder::Bracket k = recorder.bracket(time);
    if (recorder.empty()) return {};
    const Snapshot &a = recorder[k.a], &b = recorder[k.b];
    const Snapshot& near = k.fraction < 0.5 || !b.analyzed ? a : b;
    Scene s;
    s.time = time;
    applyOutcome(s, near.outcome);
    const std::vector<uint32_t> ordinals = bodyOrdinals(near.clumps, {});
    for (size_t i = 0; i < near.clumps.size(); ++i) {
        s.bodies.push_back(bodyFrom(near.clumps[i], uint32_t(i + 1), ordinals[i]));
        if (!settle(s.bodies.back(), a, b, k)) s.bodies.back().pos += s.bodies.back().vel * float(time - near.time);
    }
    return s;
}

namespace {

void applyMixed(Scene& s, const Staging& staging, const Outcome& o, double time) {
    s.mixed = true;
    s.unit = staging.params.unit();
    s.time = time;
    applyOutcome(s, o);
    s.middle = toFloat(o.middle);
    s.drift = toFloat(o.drift);
}

SceneHole holeFrom(uint32_t id, const gpu::Hole& h) {
    return {id, {h.x, h.y, h.z}, {h.vx, h.vy, h.vz}, h.horizon, h.reach, double(h.mass) + h.swallowed, {}};
}

// The black holes of a scene that are still there, and the planets beside its stars, each at its shown place.
template <class Place>
void addHoles(Scene& s, const Staging& staging, const Place& place) {
    size_t k = 0;
    for (const BodyState* b : staging.points()) {
        const std::optional<SceneHole> h = place(*b, k++);
        const bool hole = b->type == BodyType::Hole;
        if (!h) {  // swallowed since the bodies were told apart
            std::erase_if(s.bodies, [&](const SceneBody& x) { return x.id == b->id && (x.kind == ClumpKind::Hole) == hole; });
            continue;
        }
        if (hole) s.holes.push_back(*h);
        for (SceneBody& x : s.bodies)
            if ((x.kind == ClumpKind::Hole) == hole && x.id == h->id) {
                x.pos = h->pos;
                x.vel = h->vel;
                if (hole) x.radius = kShadow * h->horizon;
            }
    }
}

// Lets the bodies of a scene go on by themselves, and all matter that is to be seen as if it were one ball: as a whole nothing
// but the black holes can pull it anywhere.
void goOn(Scene& s, double time) {
    std::vector<Mover> all, ball;
    double matter = 0;
    for (const SceneBody& b : s.bodies) {
        const bool hole = b.kind == ClumpKind::Hole;
        const double mass = b.massLunar * units::kLunarMass;
        all.push_back({toDouble(b.pos), toDouble(b.vel), mass, hole ? 0.0 : double(b.radius), hole ? double(b.radius) : 0.0});
        if (hole) ball.push_back(all.back());
        else matter += mass;
    }
    ball.push_back({toDouble(s.middle), toDouble(s.drift), matter, double(s.extent)});
    moveOn(all, time);
    moveOn(ball, time);
    for (size_t i = 0; i < all.size(); ++i) {
        s.bodies[i].pos = toFloat(all[i].pos);
        s.bodies[i].vel = toFloat(all[i].vel);
    }
    s.middle = toFloat(ball.back().pos);
    s.drift = toFloat(ball.back().vel);
}

// What was found at the moment `from`, moved on to `time`.
Scene wentOn(const Staging& staging, const std::vector<Clump>& clumps, const Outcome& outcome, double from, double time) {
    Scene s;
    applyMixed(s, staging, outcome, time);
    const std::vector<uint32_t> ordinals = bodyOrdinals(clumps, staging);
    for (size_t i = 0; i < clumps.size(); ++i) s.bodies.push_back(bodyFrom(clumps[i], uint32_t(i + 1), ordinals[i]));
    goOn(s, time - from);
    return s;
}

// All but the black holes as the recorded moments around `time` tell it, if they do. What there is comes from the nearer one,
// where it is from both.
std::optional<Scene> fromMoments(const Staging& staging, const Recorder& recorder, double time) {
    if (recorder.empty()) return {};
    const Recorder::Bracket k = recorder.bracket(time);
    const Snapshot &a = recorder[k.a], &b = recorder[k.b];
    const Snapshot& near = (k.fraction < 0.5 && !a.clumps.empty()) || b.clumps.empty() ? a : b;
    if (near.clumps.empty()) return {};  // still in analysis
    Scene s = wentOn(staging, near.clumps, near.outcome, near.time, time);
    if (k.a == k.b || a.clumps.empty() || b.clumps.empty()) return s;
    for (SceneBody& body : s.bodies) settle(body, a, b, k);
    const Outcome &x = a.outcome, &y = b.outcome;
    s.middle = between(toFloat(x.middle), toFloat(x.drift), toFloat(y.middle), toFloat(y.drift), float(k.fraction), float(k.duration));
    s.drift = toFloat(lerp(x.drift, y.drift, k.fraction));
    s.extent = float(std::lerp(x.extent, y.extent, k.fraction));
    return s;
}

}  // namespace

Scene mixedFromStaging(const Staging& staging, double time) {
    Scene s;
    applyMixed(s, staging, {}, time);
    const auto kind = [](BodyType t) { return t == BodyType::Hole ? ClumpKind::Hole : t == BodyType::Star ? ClumpKind::Star : ClumpKind::Planet; };
    const BodyState &main = *staging.find(1), *heaviest = nullptr;
    double all = 0;
    for (const BodyState& b : staging.bodies) {
        SceneBody x;
        x.id = b.id;
        x.kind = kind(b.type);
        x.ordinal = b.ordinal;
        x.pos = toFloat(b.pos);
        x.vel = toFloat(b.vel);
        x.radius = float(b.radius);
        x.massLunar = b.mass / units::kLunarMass;
        x.distance = length(b.pos - main.pos);
        x.orbit = elementsFromState(b.pos - main.pos, b.vel - main.vel, main.mass + b.mass);
        s.bodies.push_back(x);
        if (!b.solid()) continue;
        s.middle += x.pos * float(b.mass);
        s.drift += x.vel * float(b.mass);
        all += b.mass;
        if (!heaviest || b.mass > heaviest->mass) heaviest = &b;
    }
    s.middle = s.middle / float(all);
    s.drift = s.drift / float(all);
    for (const BodyState& b : staging.bodies)
        if (b.solid()) s.extent = std::max(s.extent, length(toFloat(b.pos) - s.middle) + float(b.radius));
    std::stable_partition(s.bodies.begin(), s.bodies.end(), [](const SceneBody& b) { return b.id == 1; });
    s.planetMass = main.mass;
    s.planetRadius = float(main.radius);
    if (main.type == BodyType::Hole) s.roche = float(heaviest->radius * std::cbrt(main.mass / heaviest->mass));
    if (time > 0) goOn(s, time);
    addHoles(s, staging, [&](const BodyState& b, size_t) -> std::optional<SceneHole> {
        const SceneBody& x = *s.find(b.id);
        return SceneHole{b.id, x.pos, x.vel, float(b.radius), float(b.reach), b.mass};
    });
    return s;
}

Scene mixedFromAnalysis(const Staging& staging, const Recorder& recorder, const std::vector<Clump>& clumps, const Outcome& outcome,
                        double at, const gpu::SimState& live, double time) {
    if (clumps.empty()) return mixedFromStaging(staging, time);
    // The latest is often of a moment that the picture has yet to reach, and by then a star that is blown apart is far larger.
    std::optional<Scene> told = fromMoments(staging, recorder, time);
    Scene s = told ? std::move(*told) : wentOn(staging, clumps, outcome, at, time);
    for (SceneBody& b : s.bodies) {  // which particles are whose is known as of the latest
        const auto same = std::find_if(clumps.begin(), clumps.end(), [&](const Clump& c) { return c.id == b.id; });
        b.slot = same == clumps.end() ? 0 : uint32_t(same - clumps.begin()) + 1;
    }
    // Where the holes are the solver tells in every frame.
    const float dt = float(time - (double(live.timeHi) + live.timeLo + live.holesAhead));
    addHoles(s, staging, [&](const BodyState& b, size_t i) -> std::optional<SceneHole> {
        SceneHole h = holeFrom(b.id, live.hole[i]);
        if (h.mass <= 0) return {};
        const Vec3f pull{live.hole[i].ax, live.hole[i].ay, live.hole[i].az};
        h.pos += h.vel * dt + pull * (0.5f * dt * dt);
        h.vel += pull * dt;
        return h;
    });
    return s;
}

Scene mixedFromRecording(const Staging& staging, const Recorder& recorder, double time) {
    if (recorder.empty()) return mixedFromStaging(staging, time);
    const Recorder::Bracket k = recorder.bracket(time);
    const Snapshot &a = recorder[k.a], &b = recorder[k.b];
    const float t = float(k.fraction), dt = float(k.duration);
    std::optional<Scene> told = fromMoments(staging, recorder, time);
    Scene s = told ? std::move(*told) : mixedFromStaging(staging, time);
    s.holes.clear();
    addHoles(s, staging, [&](const BodyState& body, size_t i) -> std::optional<SceneHole> {
        const SceneHole x = holeFrom(body.id, a.state.hole[i]), y = holeFrom(body.id, b.state.hole[i]);
        if (x.mass <= 0) return {};
        if (y.mass <= 0) return k.fraction < 0.5 ? std::optional(x) : std::nullopt;
        SceneHole h = y;
        h.pos = between(x.pos, x.vel, y.pos, y.vel, t, dt);
        h.vel = lerp(x.vel, y.vel, t);
        h.horizon = std::lerp(x.horizon, y.horizon, t);
        h.reach = std::lerp(x.reach, y.reach, t);
        h.mass = std::lerp(x.mass, y.mass, k.fraction);
        return h;
    });
    return s;
}

// In a scene of stars: a planet, or what a black hole has left of one. What is left of all stars has the first name.
static bool planetary(const SceneBody& b) { return b.kind == ClumpKind::Planet || (b.kind == ClumpKind::Clump && b.id > 1); }

// The names of the bodies and of the rings around Earth.
static void names(DrawList& d, Tags& tags, const ScenePaint& p) {
    const Scene& s = p.scene;
    // Tags lean away from Earth; Earth's own sits on the left, where the next blow does not come from.
    float x, y, depth, earthX = 0;
    d.camera().project(s.earth().pos, earthX, y, depth);
    if (s.mixed) {  // or, in a scene, from the middle of all that is seen
        float sum = 0, seen = 0;
        for (const SceneBody& b : s.bodies)
            if (d.camera().project(b.pos, x, y, depth) && tags.sees(x, y, 0, 0)) sum += x, ++seen;
        if (seen > 0) earthX = sum / seen;
    }
    for (const SceneBody& b : s.bodies) {
        float bx, by, bz;
        if (!d.camera().project(b.pos, bx, by, bz)) continue;
        const float dots = b.radius / d.camera().pixelSize(bz);
        // Most black holes are too small to be seen from here, and so is a planet beside stars. A little ring says where it is.
        const bool planet = s.mixed && s.unit.length > 1 && planetary(b);
        if ((b.kind == ClumpKind::Hole && kShadow * dots < d.dp(3)) || (planet && dots < d.dp(3)))
            d.circle(b.pos, d.camera().right, d.camera().up, d.dp(planet ? 6 : 4) * d.camera().pixelSize(bz), bodyColor(b.kind), {planet ? 1.0f : 1.4f, 0.0f, 0.0f}, 24);
    }
    // From the ground only what is above the horizon has a name to show.
    auto hidden = [&](const SceneBody& b) {
        if (!p.grounded) return false;
        const Vec3f eye = d.camera().eye - s.earth().pos, way = normalize(b.pos - d.camera().eye);
        const float along = dot(eye, way), limit = 0.97f * s.planetRadius;
        return b.kind == ClumpKind::Earth || (along < 0 && dot(eye, eye) - along * along < limit * limit);
    };
    auto memory = [&](size_t slot) { return p.labelMemory ? &(*p.labelMemory)[slot] : nullptr; };
    const size_t slots = p.labelMemory ? p.labelMemory->size() - 2 : 1;  // the last two are for the rings
    const auto glide = [&](size_t slot) { return s.mixed && p.labelGlide ? &(*p.labelGlide)[slot] : nullptr; };
    if (p.labelGlide)
        for (TagGlide& t : *p.labelGlide) t.before = std::exchange(t.drawn, false);
    size_t shown = 0;
    for (const SceneBody& b : s.bodies)
        if (!hidden(b) && shown++ < 8)
            label(d, tags, s, b, b.kind == ClumpKind::Earth ? earthX + 1.0f : earthX, p.trackId == b.id && b.id > 1,
                  memory(b.id % slots), glide(b.id % slots), p.seconds);
    const Vec3f c = s.earth().pos;
    // Beside the ring at some angle, on the side away from its center.
    float cx, cy;
    if (!d.camera().project(c, cx, cy, depth)) return;
    auto beside = [&](const Vec3f& at) -> std::optional<Vec3f> {
        if (!d.camera().project(at, x, y, depth)) return {};
        return Vec3f{x, y + d.dp(y >= cy ? 13 : -13), 0};
    };
    if ((p.overlays & OVERLAY_ROCHE) && s.roche > 0) {
        // Near the point of the ring that faces the camera, where nothing hides it.
        const Vec3f out = d.camera().eye - c;
        const float facing = std::atan2(out.y, out.x);
        tags.putAround([&](float turn) { return beside(c + Vec3f{std::cos(facing + turn), std::sin(facing + turn), 0} * s.roche); },
                       (s.mixed ? "TORN WITHIN " : "ROCHE ") + lengthText("%.2f R\x7F", double(s.roche), s.unit), 9.5f, kAmber, memory(slots));
    }
    if ((p.overlays & OVERLAY_ESCAPE) && p.escapeRadius > 0) {
        const Vec3f right = d.camera().right, up = d.camera().up;
        tags.putAround([&](float turn) { return beside(c + (up * std::cos(turn) + right * std::sin(turn)) * p.escapeRadius); },
                       "ESCAPE " + speedText(escapeSpeed(s.unit), s.unit), 9.5f, kBlue, memory(slots + 1));
    }
}

// Beside stars a planet is far too small to be seen: a point of light, and a dark one on the disc of a star that it passes.
static void planets(DrawList& d, const Scene& s) {
    const Vec3f eye = d.camera().eye;
    for (const SceneBody& b : s.bodies) {
        float x, y, depth;
        if (!planetary(b) || !d.camera().project(b.pos, x, y, depth)) continue;
        const Vec3f way = normalize(b.pos - eye);
        const bool passes = std::any_of(s.bodies.begin(), s.bodies.end(), [&](const SceneBody& c) {
            const float along = dot(c.pos - eye, way);
            return c.kind == ClumpKind::Star && along > length(b.pos - eye) && length(c.pos - eye - way * along) < c.radius;
        });
        const float size = d.camera().pixelSize(depth), earths = float(b.massLunar * units::kLunarMass * s.unit.mass());
        const float dots = std::max(b.radius / size, d.dp(std::max(2.2f + 0.25f * std::log2(earths), 1.3f)));
        d.circle(b.pos, d.camera().right, d.camera().up, 0.5f * dots * size, passes ? rgb(0x1A1008) : rgb(0xD6E6FF), {dots / d.dp(1), 0.0f, 1.0f}, 12);
    }
}

void paintScene(DrawList& d, const ScenePaint& p) {
    const Scene& s = p.scene;
    if ((p.overlays & OVERLAY_TRAILS) && p.history) {
        trails(d, p);
        if (const SceneBody* b = s.find(p.trackId)) orbitEllipse(d, s, *b);
    }
    if (s.mixed && s.unit.length > 1) planets(d, s);
    Tags tags(d);
    float x, y, depth;
    for (const SceneBody& b : s.bodies) {
        const float glow = b.kind == ClumpKind::Star ? d.dp(9) : 0.0f;  // of a star that is far away there is more than its disc
        if (d.camera().project(b.pos, x, y, depth)) tags.addBody(x, y, std::max(b.radius / d.camera().pixelSize(depth), glow));
        if (const std::optional<Oval> o = ovalOf(d.camera(), s, b)) tags.addOval(*o);
    }
    if (p.staging && s.mixed) outlook(d, tags, p);
    else if (p.staging) approach(d, tags, p);
    if ((p.overlays & OVERLAY_LABELS) && s.hasEarth()) names(d, tags, p);
    if (p.overlays & OVERLAY_GRID) gridNumbers(d, tags, s.unit);
}

}  // namespace theia

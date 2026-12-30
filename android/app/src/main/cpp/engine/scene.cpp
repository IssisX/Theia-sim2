#include "engine/scene.h"

#include <cstdio>
#include <limits>
#include <numeric>
#include <optional>
#include <utility>

#include "core/star.h"
#include "core/units.h"

namespace theia {
Tides tidesOn(const Scene& s, const SceneBody& b) {
    const bool torn = b.kind == ClumpKind::Clump;  // what is left of it spreads along the way it goes
    Tides t;
    float pull = 0;
    for (const SceneHole& h : s.holes) {
        const Vec3f to = h.pos - b.pos;
        const float one = b.radius * float(std::cbrt(h.mass / (b.massLunar * units::kLunarMass))) / std::max(length(to), 1e-6f);
        if (one <= pull) continue;
        pull = one;
        t.along = normalize(torn ? b.vel - h.vel : to);
    }
    t.done = torn ? 2.0f : smoothstep(0.35f, 0.8f, pull) + smoothstep(0.8f, 1.0f, pull);
    t.longer = 1 + 0.9f * smoothstep(0.35f, 1.0f, torn ? 1.0f : pull) + (torn ? 1.6f * smoothstep(1.0f, 2.2f, pull) : 0.0f);
    return t;
}

float drawnRadius(const CameraMatrices& view, const Scene& s, const SceneBody& b, float dp) {
    const float earths = float(b.massLunar * units::kLunarMass * s.unit.mass()), depth = std::max(dot(b.pos - view.eye, view.forward), 1e-6f);
    return std::max(b.radius, dp * std::max(2.2f + 0.25f * std::log2(earths), 1.3f) * view.pixelSize(depth));
}

namespace {

constexpr Color kInk = rgb(0xEAF0F3), kMuted = rgb(0x9FB0BA), kAmber = rgb(0xF4B63F), kCyan = rgb(0x67D6F5),
                kBlue = rgb(0x6FA6FF), kRust = rgb(0xF2794B), kStar = rgb(0xFFD88A), kHole = rgb(0xC3B1FF),
                kGalaxy = rgb(0xBFD0FF);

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

std::string speedText(double v, const units::Unit& unit) { return rounded(units::mph(v * unit.speed())) + " mph"; }

// `earths`: how to say it in Earth radii.
std::string lengthText(const char* earths, double v, const units::Unit& unit) {
    if (unit.galaxies()) return rounded(v * unit.length / units::kLightYear) + " light-years";
    if (unit.length > 1) return format(v < 9.95 ? "%.1f Sun radii" : "%.0f Sun radii", v);
    return unit.length < 1 ? rounded(v * unit.length / units::kMile) + " mi" : format(earths, v);
}

// Of a body in a scene: stars, black holes and galaxies in Suns, planets in Earths.
std::string weightText(double earths, ClumpKind kind) {
    const double suns = earths / units::kSunEarths;
    if (kind == ClumpKind::Galaxy) return suns >= 0.9995e12 ? format("%.1f trillion Suns", suns * 1e-12) : format("%.0f billion Suns", suns * 1e-9);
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
        case ClumpKind::Galaxy: return kGalaxy;
        default: return rgb(0xD5C6B0);
    }
}

ClumpKind kindOf(BodyType t) {
    return t == BodyType::Hole ? ClumpKind::Hole : t == BodyType::Star ? ClumpKind::Star : t == BodyType::Galaxy ? ClumpKind::Galaxy : ClumpKind::Planet;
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

// Most black holes are too small to be seen from here, and so is a planet beside stars. A little ring says where it is: how
// large that is in pixels, 0 without one.
float ringAround(const DrawList& d, const Scene& s, const SceneBody& b, float depth) {
    const float dots = b.radius / d.camera().pixelSize(depth);
    if (b.kind == ClumpKind::Hole) return kShadow * dots < d.dp(3) ? d.dp(4) : 0;
    return s.mixed && s.unit.length > 1 && b.planetary() && dots < d.dp(3) ? d.dp(6) : 0;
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

// A ring in space, a line or a tube.
struct Ring {
    Vec3f center, u, v;
    float radius = 0, tube = 0;
    // `out`: from its middle, 1 is its outer edge and -1 its inner one.
    Vec3f at(float turn, float out = 0) const { return center + (u * std::cos(turn) + v * std::sin(turn)) * (radius + out * tube); }
    std::vector<Vec3f> way() const {
        std::vector<Vec3f> all;
        for (const float out : {1.0f, 0.0f, -1.0f})
            for (int k = 0; k <= 96 && (out == 0 || tube > 0); ++k) all.push_back(at(float(kPi / 48) * float(k), out));
        return all;
    }
};
// The one around Earth within which a moon gets torn, from its near side on: nothing hides it there.
Ring rocheRing(const CameraMatrices& cam, const ScenePaint& p) {
    if (!(p.overlays & OVERLAY_ROCHE) || !p.scene.hasEarth()) return {};
    const Vec3f c = p.scene.earth().pos;
    const float facing = std::atan2(cam.eye.y - c.y, cam.eye.x - c.x);
    return {c, {std::cos(facing), std::sin(facing), 0}, {-std::sin(facing), std::cos(facing), 0}, p.scene.roche, p.scene.gridStep > 0 ? 0 : kRocheTube};
}
// The outline of the ball that a body leaves for good at the speed of its name, from its top on. From inside there is none.
Ring escapeRing(const CameraMatrices& cam, const ScenePaint& p) {
    if (!(p.overlays & OVERLAY_ESCAPE) || !p.scene.hasEarth()) return {};
    const Vec3f c = p.scene.earth().pos, away = cam.eye - c;
    const float far = length(away), lean = p.escapeRadius / far;
    if (!(lean < 1)) return {};
    const Vec3f n = away / far, u = normalize(cam.up - n * dot(cam.up, n));
    return {c + n * (p.escapeRadius * lean), u, cross(u, n), p.escapeRadius * std::sqrt(1 - lean * lean)};
}

struct Box { float x0, y0, x1, y1; };
bool overlap(const Box& a, const Box& b) { return a.x0 < b.x1 && a.x1 > b.x0 && a.y0 < b.y1 && a.y1 > b.y0; }

// The line from a name to its body.
struct Leader { float ax, ay, bx, by; };
bool cross(const Leader& a, const Leader& b) {
    const auto side = [](const Leader& l, float x, float y) { return (l.bx - l.ax) * (y - l.ay) - (l.by - l.ay) * (x - l.ax); };
    return side(a, b.ax, b.ay) * side(a, b.bx, b.by) < 0 && side(b, a.ax, a.ay) * side(b, a.bx, a.by) < 0;
}
// Whether it goes through a text, or has an end in it.
bool cuts(const Leader& l, const Box& b) {
    const auto in = [&](float x, float y) { return x > b.x0 && x < b.x1 && y > b.y0 && y < b.y1; };
    return in(l.ax, l.ay) || in(l.bx, l.by) || cross(l, {b.x0, b.y0, b.x1, b.y1}) || cross(l, {b.x0, b.y1, b.x1, b.y0});
}

// How bad it is when texts, lines and bodies of a scene are in each other's way, and when a name is missing. A name only moves
// for one of these. The rest says which of the good places is the best: the line starts free of other bodies, no way under the
// text, close to its body, some room around it.
constexpr int kOnText = 4096, kMissing = 3072, kOnBody = 2048, kLineThrough = 1024, kLinesCross = 512, kOnTrail = 320, kMoves = 160;
constexpr int kOnWay = 64, kFromOther = 48, kFarther = 12, kNear = 6;
// How much better all places have to be together for names to go there once nothing moves any more. To get off a way it is worth
// standing as far out as a name can.
constexpr int kTidier = kFarther + 4;

// One of the places where a text can stand, the line to its body, and what is in its way there even without the other texts.
struct Spot {
    Box box;
    Leader line;
    int cost;
};
Box wider(const Box& b, float by) { return {b.x0 - by, b.y0 - by, b.x1 + by, b.y1 + by}; }
int clash(const Spot& a, const Spot& b, float room) {
    if (overlap(a.box, b.box)) return kOnText;
    return kLineThrough * (cuts(a.line, b.box) + cuts(b.line, a.box)) + kLinesCross * cross(a.line, b.line) +
           kNear * overlap(wider(a.box, room), b.box);
}

// How bad all of it is, with every text at one of its places, `at`. `between`: two texts and the places where they are.
template <class Between> int whole(const std::vector<std::vector<Spot>>& spots, const std::vector<size_t>& at, const Between& between) {
    int sum = 0;
    for (size_t i = 0; i < at.size(); ++i) {
        sum += spots[i][at[i]].cost;
        for (size_t j = 0; j < i; ++j) sum += between(i, at[i], j, at[j]);
    }
    return sum;
}

// Every text stands at one of its places, `at`. Where that is not good enough, all of them together go where it is the least bad.
void settle(const std::vector<std::vector<Spot>>& spots, std::vector<size_t>& at, float room, int goodEnough) {
    std::vector<Spot> all;
    std::vector<size_t> first;  // of the places of each text in there
    for (const std::vector<Spot>& s : spots) {
        first.push_back(all.size());
        all.insert(all.end(), s.begin(), s.end());
    }
    first.push_back(all.size());
    const auto alone = [&](size_t i, size_t k) {  // how bad a place is while the others stay
        int sum = spots[i][k].cost;
        for (size_t j = 0; j < at.size(); ++j)
            if (j != i) sum += clash(spots[i][k], spots[j][at[j]], room);
        return sum;
    };
    bool good = true;
    for (size_t i = 0; i < at.size(); ++i) {
        int least = alone(i, at[i]);
        for (size_t k = 0; least > goodEnough && k < spots[i].size(); ++k)
            if (const int sum = alone(i, k); sum < least) least = sum, at[i] = k;
        good &= least <= goodEnough;
    }
    if (good) return;
    int least = whole(spots, at, [&](size_t i, size_t k, size_t j, size_t l) { return clash(spots[i][k], spots[j][l], room); });
    std::vector<int> clashes(all.size() * all.size());  // of every place with every other one
    for (size_t a = 0; a < all.size(); ++a)
        for (size_t b = 0; b < a; ++b) clashes[a * all.size() + b] = clashes[b * all.size() + a] = clash(all[a], all[b], room);
    // The one with the fewest good places chooses first.
    std::vector<size_t> who(at.size());
    std::iota(who.begin(), who.end(), size_t(0));
    const auto choices = [&](size_t i) { return std::count_if(spots[i].begin(), spots[i].end(), [&](const Spot& s) { return s.cost < least; }); };
    std::stable_sort(who.begin(), who.end(), [&](size_t a, size_t b) { return choices(a) < choices(b); });
    // Each gets each of its places, the best ones first, and nobody looks further into what cannot be better than the best so far.
    std::vector<int> costs((at.size() + 1) * all.size());  // of all places, together with the texts that have one already
    for (size_t p = 0; p < all.size(); ++p) costs[p] = all[p].cost;
    std::vector<size_t> to(at.size());
    int looks = 4000;
    const auto place = [&](const auto& next, size_t n, int sum) -> void {
        if (n == who.size()) {
            least = sum, at = to;
            return;
        }
        const int* const now = &costs[n * all.size()];
        const auto from = [&](size_t i) { return now + first[i]; };
        int rest = 0;  // what those that come later cost at least
        for (size_t m = n + 1; m < who.size(); ++m) rest += *std::min_element(from(who[m]), from(who[m] + 1));
        const size_t i = who[n];
        std::vector<int> mine(from(i), from(i + 1));
        while (true) {
            const auto best = std::min_element(mine.begin(), mine.end());
            if (*best >= least - sum - rest || --looks < 0) return;
            to[i] = size_t(best - mine.begin());
            const int* const with = &clashes[(first[i] + to[i]) * all.size()];
            int* const then = &costs[(n + 1) * all.size()];
            for (size_t p = 0; p < all.size(); ++p) then[p] = now[p] + with[p];
            next(next, n + 1, sum + *best);
            *best = std::numeric_limits<int>::max();
        }
    };
    place(place, 0, 0);
}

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
    bool fits(const Box& b) const { return inFree(b) && !onWay(b); }
    void take(const Box& b) { taken_.push_back(b); }
    // A drawn line. What is placed after it stays off it.
    void takeLine(const Vec3f& from, const Vec3f& to) {
        float ax, ay, bx, by, depth;
        if (!d_.camera().project(from, ax, ay, depth) || !d_.camera().project(to, bx, by, depth)) return;
        const float half = d_.dp(4);
        const int n = std::clamp(int(std::hypot(bx - ax, by - ay) / (2 * half)), 1, 64);
        for (int i = 0; i <= n; ++i) {
            const float x = std::lerp(ax, bx, float(i) / float(n)), y = std::lerp(ay, by, float(i) / float(n));
            ways_.push_back({x - half, y - half, x + half, y + half});
        }
    }

    // The same for a way through a scene. The eye can be so near to its body that one piece of it is longer than the display, or
    // comes from ahead and passes the eye: it ends where it is drawn no longer. `followed`: it is the trail, the orbit or the way
    // ahead of the body that one follows. The camera rides along, so they hardly turn, and the name of that body gets out of their
    // way.
    void takeWay(std::span<const Vec3f> way, bool followed) {
        const CameraMatrices& c = d_.camera();
        if (!followed) begins_.push_back(lines_.size());
        const float least = d_.dp(8);  // shorter pieces make no difference for a text
        struct End {
            Vec3f seen;
            float x = 0, y = 0, depth = 0;
            bool ahead = false;
        };
        const auto endAt = [&](const Vec3f& seen) {
            End e{seen};
            e.ahead = c.onDisplay(seen, e.x, e.y, e.depth);
            return e;
        };
        // `to`, or how far a piece from one that is drawn is drawn toward it.
        const auto until = [&](const End& from, const End& to) {
            return to.depth >= c.nearest ? to : endAt(lerp(from.seen, to.seen, (from.depth - c.nearest) / (from.depth - to.depth)));
        };
        End last;
        bool goesOn = false;
        for (size_t i = 0; i < way.size(); ++i) {
            bool swallowed = false;
            const End now = endAt(c.seenAt(way[i], &swallowed));
            if (goesOn && !swallowed && std::max(last.depth, now.depth) > c.nearest) {
                const End a = until(now, last), b = until(last, now);
                if (now.depth >= c.nearest && last.depth >= c.nearest && i + 1 < way.size() && std::hypot(b.x - a.x, b.y - a.y) < least) continue;
                if (a.ahead && b.ahead && std::max(a.x, b.x) > 0 && std::min(a.x, b.x) < c.width && std::max(a.y, b.y) > 0 && std::min(a.y, b.y) < c.height)
                    (followed ? trail_ : lines_).push_back({a.x, a.y, b.x, b.y});
            }
            goesOn = !swallowed;
            last = now;
        }
    }
    bool onTrail(const Box& b) const { return on(trail_, b); }
    // The line to a name that is written.
    void takeLeader(const Leader& l) {
        begins_.push_back(lines_.size());
        lines_.push_back(l);
    }

    // Tags cover neither bodies nor each other as long as there is room elsewhere.
    void addBody(uint32_t id, float x, float y, float r) {
        bodies_.push_back({x, y, r});
        ids_.push_back(id);
    }
    // A row of balls that fill it.
    void addOval(uint32_t id, const Oval& o) {
        const float flat = o.wide * o.wide - o.high * o.high;
        for (int i = -4; i <= 4; ++i) {
            const float t = o.wide * float(i) / 4.5f, r = std::abs(t) * o.wide < flat ? o.high * std::sqrt(1 - t * t / flat) : o.wide - std::abs(t);
            addBody(id, o.x + t * o.along.x, o.y + t * o.along.y, r);
        }
    }
    bool clear(const Box& b) const { return fits(b) && !onBody(b); }
    // What is in the way of a text and of the line to its body, `id`.
    int trouble(const Spot& s, uint32_t id = 0) const {
        bool fromOther = false;
        for (size_t i = 0; i < bodies_.size(); ++i)
            fromOther |= ids_[i] != id && std::hypot(bodies_[i].x - s.line.ax, bodies_[i].y - s.line.ay) < 0.9f * bodies_[i].z;
        return kOnText * !inFree(s.box) + kOnBody * onBody(s.box) + kOnWay * waysUnder(s.box) + kNear * !clear(wider(s.box, room())) +
               kLineThrough * (crossesText(s.line) + crossesBody(s.line)) + kFromOther * fromOther;
    }
    // As much of it around a text is better than less.
    float room() const { return d_.dp(12); }

    // The place a centered text takes.
    Box boxOf(const Vec3f& at, const std::string& s, float size) const {
        const float w = d_.textWidth(s, size) * 0.5f + d_.dp(3), h = d_.dp(size) * 0.62f;
        return {at.x - w, at.y - h, at.x + w, at.y + h};
    }
    void takeText(const Box& b) {
        take(b);
        texts_.push_back(b);
    }
    bool crossesText(const Leader& l) const {
        return std::any_of(texts_.begin(), texts_.end(), [&](const Box& t) { return cuts(l, t); });
    }
    // Whether a line goes right across a body. It may begin at the rim of one, or in front of it.
    bool crossesBody(const Leader& l) const {
        const Vec3f from{l.ax, l.ay, 0}, way{l.bx - l.ax, l.by - l.ay, 0};
        return std::any_of(bodies_.begin(), bodies_.end(), [&](const Vec3f& c) {
            const Vec3f to{c.x - l.ax, c.y - l.ay, 0};
            const float t = std::clamp(dot(to, way) / std::max(dot(way, way), 1e-6f), 0.0f, 1.0f);
            return c.z > d_.dp(3) && length(from + way * t - Vec3f{c.x, c.y, 0}) < 0.9f * c.z && length(to) >= 0.9f * c.z;
        });
    }
    // Centers the text on the first wish that is free, or free once it is pushed inside, otherwise on the first one.
    void put(const std::vector<Vec3f>& wishes, const std::string& s, float size, const Color& c) {
        auto box = [&](const Vec3f& p) { return boxOf(p, s, size); };
        const float w = d_.textWidth(s, size) * 0.5f + d_.dp(3), h = d_.dp(size) * 0.62f;
        Vec3f at = wishes.front();
        if (!sees(at.x, at.y, w, h)) return;
        auto free = std::find_if(wishes.begin(), wishes.end(), [&](const Vec3f& p) { return fits(box(p)); });
        if (free == wishes.end()) free = std::find_if(wishes.begin(), wishes.end(), [&](const Vec3f& p) { return fits(box(p + inward(box(p)))); });
        if (free != wishes.end()) at = *free;
        at = at + inward(box(at));
        takeText(box(at));
        d_.text(at.x, at.y, s, size, c, Align::Center);
    }
    // A text that makes room for the names of a scene: all places where it can stand, the best ones first. `below`: a second line.
    enum Which : uint8_t { kForecast, kArrow, kOffset };
    struct Loose {
        Which which;
        std::string text, below;
        float size;
        Color color;
        std::vector<Vec3f> at;
        std::vector<Spot> spots;
        size_t pick = 0;
        int whose = 0;  // told apart in the memory of its place: that of another body starts anew
    };
    std::vector<Loose> loose;
    // Keeps such a text until it is written, if there is a place for it where less than `tooMuch` is in its way. Close to the
    // edge it is pushed back into view. `farther`: how much worse each place is than the one before.
    bool offer(Which which, int tooMuch, const std::vector<Vec3f>& places, const std::string& s, float size, const Color& c, const std::string& below = "",
               int farther = 1) {
        Loose l{which, s, below, size, c, {}, {}};
        const auto boxAt = [&](const Vec3f& p) {
            const Box one = boxOf(p, s, size), two = below.empty() ? one : boxOf(p + Vec3f{0, d_.dp(13), 0}, below, size);
            return Box{std::min(one.x0, two.x0), one.y0, std::max(one.x1, two.x1), two.y1};
        };
        for (const Vec3f& p : places) {
            const Vec3f push = inward(boxAt(p)), at = p + push;
            Spot spot{boxAt(at), {at.x, at.y, at.x, at.y}, 0};
            spot.cost = trouble(spot) + farther * int(l.at.size()) + int(length(push) / d_.dp(4)) + (sees(p.x, p.y, 0, 0) ? 0 : 2 * kOnText) +
                        (tooMuch <= kOnBody && dot(push, push) > 0 && onWay(spot.box) ? kOnBody : 0);  // rather none than one pushed onto its ring
            l.at.push_back(at);
            l.spots.push_back(spot);
            if (spot.cost < l.spots[l.pick].cost) l.pick = l.at.size() - 1;
        }
        if (l.at.empty() || l.spots[l.pick].cost >= tooMuch) return false;
        loose.push_back(l);
        return true;
    }
    void writeLoose() {
        for (const Loose& l : loose) {
            const Vec3f& at = l.at[l.pick];
            takeText(l.spots[l.pick].box);
            d_.text(at.x, at.y, l.text, l.size, l.color, Align::Center);
            if (!l.below.empty()) d_.text(at.x, at.y + d_.dp(13), l.below, l.size, l.color, Align::Center);
        }
    }
    // Where a text is centered that stands `gap` dp beside a straight line through `at`, on the side where `out` points.
    Vec3f beside(const Vec3f& at, const Vec3f& out, const std::string& s, float size, float gap) const {
        const Box b = boxOf(at, s, size);
        return at + out * (0.5f * std::abs(out.x) * (b.x1 - b.x0) + 0.5f * std::abs(out.y) * (b.y1 - b.y0) + d_.dp(gap));
    }
    // A text about a ring, anywhere along it: at the first place that is free of 16 right outside, 16 inside, where the ring bends
    // around it, and 16 farther out, or not at all. `memory` keeps it where it was for as long as nothing gets in its way.
    void putAround(const Ring& ring, const std::string& s, float size, const Color& c, uint8_t* memory) {
        float mx, my, x, y, ax, ay, bx, by, depth;
        const CameraMatrices& cam = d_.camera();
        if (!(ring.radius > 0) || !cam.project(ring.center, mx, my, depth)) return;
        auto free = [&](int k) {
            const bool inside = k >> 4 == 1;
            const float turn = turnOf(k & 15), edge = inside ? -1.0f : 1.0f;
            if (!cam.project(ring.at(turn, edge), x, y, depth) || !cam.project(ring.at(turn - 0.02f, edge), ax, ay, depth) ||
                !cam.project(ring.at(turn + 0.02f, edge), bx, by, depth) || (ax == bx && ay == by)) return false;
            Vec3f out = normalize(Vec3f{by - ay, ax - bx, 0});
            if ((out.x * (x - mx) + out.y * (y - my) < 0) != inside) out = out * -1.0f;
            const Vec3f at = beside({x, y, 0}, out, s, size, k < 16 ? 7.0f : 20.0f);
            const Box b = boxOf(at, s, size);
            if (!clear(b)) return false;
            takeText(b);
            d_.text(at.x, at.y, s, size, c, Align::Center);
            if (memory) *memory = uint8_t(k);
            return true;
        };
        if (memory && *memory < 48 && free(*memory)) return;
        for (int k = 0; k < 48; ++k)
            if (free(k)) return;
    }
    // How far around the ring the places are: here, a bit to one side, a bit to the other ...
    static float turnOf(int k) { return float(k & 1 ? -(k + 1) / 2 : k / 2) * float(kPi / 8); }

private:
    static bool on(const std::vector<Box>& things, const Box& b) {
        return std::any_of(things.begin(), things.end(), [&](const Box& t) { return overlap(b, t); });
    }
    // Whether one of the lines goes through a text, or right beside it.
    bool on(std::span<const Leader> lines, const Box& text) const {
        const Box b = wider(text, d_.dp(3));
        return std::any_of(lines.begin(), lines.end(), [&](const Leader& l) {
            return std::max(l.ax, l.bx) > b.x0 && std::min(l.ax, l.bx) < b.x1 && std::max(l.ay, l.by) > b.y0 && std::min(l.ay, l.by) < b.y1 && cuts(l, b);
        });
    }
    bool onWay(const Box& b) const { return on(ways_, b) || on(lines_, b) || on(trail_, b); }
    int waysUnder(const Box& b) const {
        int n = on(ways_, b) + on(trail_, b);
        for (size_t i = 0; i < begins_.size(); ++i) {
            const size_t end = i + 1 < begins_.size() ? begins_[i + 1] : lines_.size();
            n += on(std::span(lines_).subspan(begins_[i], end - begins_[i]), b);
        }
        return n;
    }
    bool inFree(const Box& b) const {
        const Vec3f out = inward(b);  // of a text that was pushed inside, a digit can still be off
        return std::max(std::abs(out.x), std::abs(out.y)) < 0.01f && !on(taken_, b);
    }
    bool onBody(const Box& b) const {
        return std::any_of(bodies_.begin(), bodies_.end(), [&](const Vec3f& c) {
            return std::hypot(c.x - std::clamp(c.x, b.x0, b.x1), c.y - std::clamp(c.y, b.y0, b.y1)) < c.z;
        });
    }

    DrawList& d_;
    std::vector<Box> taken_, texts_, ways_;
    std::vector<Vec3f> bodies_;  // center and radius in pixels
    std::vector<uint32_t> ids_;  // and whose it is
    std::vector<Leader> lines_, trail_;  // the ways through a scene, and those of the body that one follows
    std::vector<size_t> begins_;         // where each way begins in `lines_`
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

// Name tag tied to the body's limb by a short leader. It stays where it was in the previous frame for as long as nothing gets in
// its way there, so tags do not hop around while bodies pass each other. Where there is no room at all a body goes without.
struct Label {
    static constexpr int kPlaces = 16;
    static constexpr float kName = 11.0f, kDetail = 9.0f;
    static constexpr uint8_t kChosen = 16, kBack = 32;  // a place that was free, and not where nobody has looked yet
    // A tag stays on its side when its body has passed the others, and it moves out while its body swells. A leader that would
    // run back under its own name ends at the edge of that.
    struct Place { float side, ax, ay, ex, ey; };

    DrawList& d;
    const Tags& view;
    uint32_t id;
    bool tracked, star = false;
    float x, y, r, limb, swell, w, h, outward;
    Color color;
    std::string name, detail;
    std::optional<Oval> disc;  // of a black hole: there the leader starts at the rim of that
    int pick = -1;             // its place, or it has none

    Label(DrawList& to, const Tags& tags, const Scene& s, const SceneBody& b, const Vec3f& seen, float awayFrom, bool followed, bool brief)
        : d(to), view(tags), id(b.id), tracked(followed), x(seen.x), y(seen.y) {
        const CameraMatrices& cam = d.camera();
        r = std::min(b.radius / cam.pixelSize(seen.z), cam.height);
        // The leader starts on the limb, on the little ring around it, or outside the corner brackets of a tracked body. Those of
        // one that has swollen since it was tracked can lie beyond the picture, and there is no way out to its edge either.
        const float room = 0.5f * std::min(cam.freeR - cam.freeL, cam.freeB - cam.freeT);
        const bool framed = tracked && r + d.dp(16) < room;
        limb = framed ? r + d.dp(9) : 0.7071f * std::max(std::min(r, float(limbOf(b, s.unit)) / cam.pixelSize(seen.z)), ringAround(d, s, b, seen.z));
        swell = std::min(r, 0.6f * room);
        disc = ovalOf(cam, s, b);
        color = bodyColor(b.kind);
        star = b.kind == ClumpKind::Star;
        name = bodyName(b.kind, b.ordinal, s.unit.length < 1);
        if (b.kind != ClumpKind::Earth && (!brief || tracked)) detail = massText(b, s);  // that one needs no explanation
        w = std::max(d.textWidth(name, kName), d.textWidth(detail, kDetail)) + d.dp(12);
        h = d.dp(detail.empty() ? 15 : 27);
        outward = x >= awayFrom ? 1.0f : -1.0f;
    }

    Place place(int k) const {
        const float side = k & 1 ? -1.0f : 1.0f, up = k & 2 ? 1.0f : -1.0f, reach = d.dp(float(12 + 18 * (k >> 2)));
        const float out = disc ? std::max(limb, 0.7071f * disc->rim(0.7071f * side, 0.7071f * up)) : limb;
        const float ax = x + side * out, ay = y + up * out, on = std::max(0.7071f * swell - out, 0.0f) + reach;
        return {side, ax, ay, ax + side * on, ay + up * on};
    }
    Box boxOf(const Place& p) const {
        const float top = p.ey - d.dp(8);
        return {p.side > 0 ? p.ex : p.ex - w, top, p.side > 0 ? p.ex + w : p.ex, top + h};
    }
    // Close to the edge a tag is pushed back into view.
    Place pushed(int k) const {
        Place p = place(k);
        const Vec3f push = view.inward(boxOf(p));
        p.ex += push.x;
        p.ey += push.y;
        return p;
    }
    bool back(const Place& p) const { return (p.ex - p.ax) * p.side <= 0; }
    Leader leader(const Place& p) const {
        if (!back(p)) return {p.ax, p.ay, p.ex, p.ey};
        const Box b = boxOf(p);
        return {p.ax, p.ay, std::clamp(p.ax, b.x0 + d.dp(8), b.x1 - d.dp(8)), std::clamp(p.ay, b.y0, b.y1)};
    }
    void take(Tags& tags) const {
        if (pick < 0) return;
        const Place p = pushed(pick);
        tags.takeText(boxOf(p));
        tags.takeLeader(leader(p));
    }
    // All its places, those away from the others first, and at the end that it has none. It rather stays where it was.
    std::vector<Spot> spots(const Tags& tags, const uint8_t* memory) {
        pick = memory && *memory & kChosen ? *memory & 15 : -1;
        std::vector<Spot> all;
        for (int k = 0; k < kPlaces; ++k) {
            const Place p = pushed(k);
            all.push_back({boxOf(p), leader(p), 0});
            all.back().cost = tags.trouble(all.back(), id) + kFarther * (k >> 2) + ((outward < 0 ? k ^ 1 : k) & 3) +
                              (tracked && tags.onTrail(all.back().box) ? kOnTrail : 0) + (pick < 0 || k == pick ? 0 : kMoves);
        }
        constexpr float kNowhere = -1e9f;
        all.push_back({{kNowhere, kNowhere, kNowhere, kNowhere}, {kNowhere, kNowhere, kNowhere, kNowhere}, tracked ? 100 * kMissing : kMissing});
        return all;
    }

    void draw(uint8_t* memory, TagGlide* glide, float seconds) const {
        if (pick < 0) return;
        const Place p = pushed(pick);
        const Leader l = leader(p);
        const uint8_t now = uint8_t(pick | kChosen | (back(p) ? kBack : 0));
        const bool elsewhere = memory && *memory != now;
        if (memory) *memory = now;
        // The two ends of the leader, how long its last piece is, and the text: from where it goes to the right, or 1: to the left.
        const float last = back(p) ? 0 : p.side * d.dp(5), tx = p.ex + p.side * d.dp(9), toLeft = p.side > 0 ? 0.0f : 1.0f;
        std::array<float, 8> off{};
        if (glide) off = glideTo(*glide, {l.ax - x, l.ay - y, l.bx - x, l.by - y, last, tx - x, p.ey - y, toLeft}, elsewhere, seconds);
        const float bx = l.bx + off[2], by = l.by + off[3];
        d.line2d(l.ax + off[0], l.ay + off[1], bx, by, color.withAlpha(0.8f), 1.0f, !star);
        if (last + off[4] != 0) d.line2d(bx, by, bx + (last + off[4]), by, color.withAlpha(0.8f), 1.0f, !star);
        const auto write = [&](const std::string& t, float sizeDp, const Color& c, float below) {
            d.text(tx + off[5] - (toLeft + off[7]) * d.textWidth(t, sizeDp), p.ey + below + off[6], t, sizeDp, c, Align::Left);
        };
        write(name, kName, color, 0);
        if (!detail.empty()) write(detail, kDetail, kMuted, d.dp(12));
        if (!tracked) return;
        const float q = r + d.dp(7), t = std::min(d.dp(9), q * 0.6f);
        for (int k = 0; k < 4; ++k) {  // corner brackets
            const float sx = k & 1 ? 1.0f : -1.0f, sy = k & 2 ? 1.0f : -1.0f;
            d.line2d(x + sx * q, y + sy * q, x + sx * (q - t), y + sy * q, color, 1.5f);
            d.line2d(x + sx * q, y + sy * q, x + sx * q, y + sy * (q - t), color, 1.5f);
        }
    }
};

// The grid of grid.frag ends 50 units out. Around a giant hole that would be a little plate before its shadow.
constexpr int kGridSteps = 10;  // of a wide one to each side
float gridStep(const Staging& s) {
    const units::Unit unit = s.params.unit();
    double far = 0, step = unit.galaxies() ? 1e4 * units::kLightYear / unit.length : 1;
    for (const BodyState& b : s.bodies) far = std::max(far, length(b.pos));
    if (!unit.galaxies() && far < 35) return 0;
    for (int k = 0; kGridSteps * step < 1.4 * far; ++k) step *= k % 3 == 1 ? 2.5 : 2;  // 1, 2, 5, 10 and so on
    return float(step);
}

// How much is left there of a line in the plane of the orbits: none in a black hole or in its glowing disc.
float besideHoles(const Scene& s, const Vec3f& at) {
    float left = 1;
    for (const SceneHole& h : s.holes) {
        const float edge = std::lerp(kShadow, std::max(h.disc.end, kShadow), smoothstep(0.0f, 0.2f, h.disc.glow)) * h.horizon;
        left *= smoothstep(1.0f, 1.8f, length(at - h.pos) / std::max(edge, 1e-6f));
    }
    return left;
}

// A line that goes on over many pieces, `at` 0 to 1 of the way, and fades to what is left of it there.
template <class At, class Left> void fadingLine(DrawList& d, int pieces, const Color& c, float width, const At& at, const Left& left) {
    Vec3f from = at(0.0f);
    float f0 = left(from);
    bool goesOn = false;
    for (int i = 1; i <= pieces; ++i) {
        const Vec3f to = at(float(i) / float(pieces));
        const float f1 = left(to);
        const bool seen = f0 + f1 > 0;
        if (seen) d.line(from, to, c.withAlpha(f0), c.withAlpha(f1), {width, 0.0f, 0.95f}, goesOn);
        goesOn = seen;
        from = to;
        f0 = f1;
    }
}

// The plane that the bodies of a wide scene go around each other in. It is drawn as lines, because a black hole bends the light that
// comes from there as it does with all else.
void wideGrid(DrawList& d, const Scene& s, float shown) {
    const float step = s.gridStep, reach = kGridSteps * step;
    const auto left = [&](const Vec3f& p) { return (1 - smoothstep(0.7f, 1.0f, length(p) / reach)) * besideHoles(s, p); };
    for (int axis = 0; axis < 2; ++axis)
        for (int k = 1 - kGridSteps; k < kGridSteps; ++k) {
            const float aside = float(k) * step, half = std::sqrt(reach * reach - aside * aside);
            const Color c = rgb(0x6B8C9E, shown * (k == 0 ? 0.75f : k % 5 == 0 ? 0.5f : 0.3f));
            fadingLine(d, 4 * kGridSteps, c, k == 0 ? 0.9f : 0.7f, [&](float t) {
                const float along = half * (2 * t - 1);
                return axis ? Vec3f{aside, along, 0} : Vec3f{along, aside, 0};
            }, left);
        }
}

// Only where nothing else is written: what a planet is called matters more, and every tenth number is enough.
void gridNumbers(DrawList& d, Tags& tags, const Scene& s) {
    const Color c = rgb(0x8FA6B2, 0.9f);
    const units::Unit& unit = s.unit;
    const float fifth = s.gridStep > 0 ? kGridSteps / 5 * s.gridStep : 10;  // of the way from the middle to where the grid ends
    const CameraMatrices& cam = d.camera();
    float x0, y0, x1, y1, depth;
    for (int axis = 0; axis < 2; ++axis) {
        auto at = [axis](float v) { return axis ? Vec3f{0, v, 0} : Vec3f{v, 0, 0}; };
        for (int k = -5; k <= 5; ++k) {
            if (k == 0) continue;
            const float v = float(k) * fifth;
            if (!cam.project(at(v), x0, y0, depth) || !cam.project(at(v * 0.8f), x1, y1, depth)) continue;
            const float gap = std::hypot(x1 - x0, y1 - y0);  // on-screen size of two grid units
            const float fade = std::clamp((gap / d.dp(1) - 5.0f) / 8.0f, 0.0f, 1.0f) * (s.gridStep > 0 ? besideHoles(s, at(v)) : 1.0f);
            if (fade <= 0.0f || (k % 2 && std::abs(k) != 5 && gap < d.dp(10))) continue;
            const std::string text = (v < 0 ? "^" : "+") + (unit.length < 1 ? lengthText("", std::abs(v), unit) :
                                  rounded(std::abs(v) * (unit.galaxies() ? unit.length / units::kLightYear : 1.0)) + (std::abs(k) != 5 ? "" :
                                  unit.galaxies() ? " light-years" : unit.length > 1 ? " Sun radii" : " R\x7F"));
            // Beside its axis, on the same side in space from wherever one looks, or it would hop while the view turns.
            float sx, sy;
            if (!cam.project(at(v) + (axis ? Vec3f{0.2f * fifth, 0, 0} : Vec3f{0, -0.2f * fifth, 0}), sx, sy, depth)) continue;
            Vec3f out = Vec3f{y0 - y1, x1 - x0, 0} / gap;
            if (out.x * (sx - x0) + out.y * (sy - y0) < 0) out = out * -1.0f;
            const Vec3f place = tags.beside({x0, y0, 0}, out, text, 9.0f, 3.5f);
            const Box box = tags.boxOf(place, text, 9.0f);
            if (!tags.clear(box)) continue;
            tags.take(box);
            d.text(place.x, place.y, text, 9.0f, c.withAlpha(fade), Align::Center, 0.6f);
        }
    }
}

// Where a body is between two moments that know its place and its speed.
Vec3f between(const Vec3f& p0, const Vec3f& v0, const Vec3f& p1, const Vec3f& v1, float t, float duration) {
    const float t2 = t * t, t3 = t2 * t;
    return p0 * (2 * t3 - 3 * t2 + 1) + v0 * ((t3 - 2 * t2 + t) * duration) + p1 * (3 * t2 - 2 * t3) + v1 * ((t3 - t2) * duration);
}

// How fast it goes along that way there.
Vec3f speedBetween(const Vec3f& p0, const Vec3f& v0, const Vec3f& p1, const Vec3f& v1, float t, float duration) {
    if (duration <= 0) return v0;
    return (p1 - p0) * (6 * t * (1 - t) / duration) + v0 * ((1 - t) * (1 - 3 * t)) + v1 * (t * (3 * t - 2));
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

void trails(DrawList& d, Tags& tags, const ScenePaint& p) {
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
        const bool alone = mixed && p.scene.unit.length > 1 && b.planetary();  // without particles: see globe.glsl
        // The way of a hole is gone by the time it gets to its glowing disc, and that of a star or a planet when it gets to that,
        // or from close by it would be a stick in a ball: how much of it is left at a place. From afar a star is the glare around it.
        constexpr float kGone = 1.2f, kWhole = 2.2f;  // in radii of the body
        const std::optional<Oval> disc = ovalOf(d.camera(), p.scene, b);
        float x0, y0, away;
        const bool large = mixed && !hole && p.scene.unit.length > 1 && d.camera().project(b.pos, x0, y0, away);
        const double start = std::max(oldest, path[0].time), span = std::max(p.scene.time - start, 1e-9);
        const float glare = large ? std::min(d.dp(4) * d.camera().pixelSize(away), 0.03f * float(span) * length(b.vel - fast0)) : 0;
        const float ball = !mixed || hole ? 0 : alone ? drawnRadius(d.camera(), p.scene, b, d.dp(1)) : std::max(b.radius, glare);
        // Beside a star or a planet that is seen large a trail as wide as from afar would be a bar.
        const float fine = large ? smoothstep(d.dp(8), d.dp(40), ball / d.camera().pixelSize(away)) : 0, most = std::lerp(0.55f, 0.35f, fine);
        const auto left = [&](const Vec3f& at) {
            float x, y, depth;
            if (ball > 0) return std::clamp((length(at - path.back().pos) / ball - kGone) / (kWhole - kGone), 0.0f, 1.0f);
            if (!disc || !d.camera().project(from0 + at, x, y, depth)) return 1.0f;
            return std::clamp((1 / disc->rim(x - disc->x, y - disc->y) - 1) / 0.35f, 0.0f, 1.0f);
        };
        Vec3f from = path[0].pos;
        float f0 = 0, left0 = left(from);
        bool goesOn = false;
        const bool followed = mixed && b.id == p.trackId;
        std::vector<Vec3f> shown;
        const auto go = [&](const Vec3f& to, float f1) {
            const float left1 = left(to);
            const bool inside = length(from - path.back().pos) < hidden;
            const bool seen = f1 > 0 && left0 + left1 > 0 && !(hole && inside);
            if (seen && followed) shown.insert(shown.end(), {from0 + from, from0 + to});
            if (seen)
                d.line(from0 + from, from0 + to, c.withAlpha(most * left0 * f0 * f0), c.withAlpha(most * left1 * f1 * f1),
                       {0.6f + 2.6f * f0 * (1 - 0.75f * fine), 0.0f, inside || alone ? 1.0f : 0.8f}, goesOn);
            goesOn = seen;
            left0 = left1;
            from = to;
            f0 = f1;
        };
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
                if (ball > 0) {  // one piece can be far longer than the body is wide
                    const Vec3f start = from;
                    const float f = f0, away = length(start - path.back().pos), nearer = length(to - path.back().pos);
                    for (const float edge : {kWhole * ball, kGone * ball}) {
                        if (away <= edge || nearer >= edge) continue;
                        const float share = (away - edge) / (away - nearer);
                        go(lerp(start, to, share), std::lerp(f, f1, share));
                    }
                }
                go(to, f1);
            }
        }
        tags.takeWay(shown, true);
    }
}

// Osculating ellipse of the tracked clump, so the listed elements can be seen.
void orbitEllipse(DrawList& d, const Scene& s, const SceneBody& b) {
    if (&b == &s.earth() || !b.orbit.bound || b.orbit.apoapsis > 120) return;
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
    // What is told about a point, `gap` dp beside it or beside the circle around it. All of it keeps off all the lines, so it comes last.
    struct Text { Tags::Which which; Vec3f at; float radius, gap; std::string text; Color color; };
    std::vector<Text> texts;

    d.polyline(t.path, target, kAmber.withAlpha(0.95f), (t.hits ? kRust : kBlue).withAlpha(0.95f), {2.0f, 8.0f, 0.35f});
    std::vector<Vec3f> way;
    for (const Vec3f& at : t.path) way.push_back(target + at);
    tags.takeWay(way, false);
    if (t.hits) {
        const Vec3f contact = target + toFloat(t.contactPos);
        const float radius = float(s.impactor.radius);
        d.circle(contact, right, up, radius, kRust.withAlpha(0.9f), {1.4f, 5.0f, 0.2f});
        tags.takeWay(Ring{contact, right, up, radius}.way(), false);
        // Impact parameter: distance from Earth's center to the line of flight at contact.
        const Vec3f dir = normalize(toFloat(t.contactVel));
        const Vec3f rel = toFloat(t.contactPos);
        const Vec3f foot = target + rel - dir * dot(rel, dir);
        d.line(contact, foot, kMuted.withAlpha(0.7f), kMuted.withAlpha(0.7f), {1.0f, 4.0f, 0.2f});
        tags.takeLine(contact, foot);
        const float b = length(foot - target);
        if (b > 0.05f) {
            d.arrow(target, foot, kCyan, {1.8f, 0.0f, 0.1f});
            tags.takeLine(target, foot);
            texts.push_back({Tags::kOffset, foot, 0, 12, format("b %.2f", double(b) / s.contactDistance), kCyan});
        }
        texts.push_back({Tags::kForecast, contact, radius, 11, format("%.0f` ~ ", t.impactAngleDeg) + speedText(t.impactSpeed, p.scene.unit), kRust});
    } else if (t.path.size() > 2) {
        size_t nearest = 0;
        for (size_t i = 1; i < t.path.size(); ++i)
            if (length(t.path[i]) < length(t.path[nearest])) nearest = i;
        const Vec3f at = target + t.path[nearest];
        d.line(target, at, kBlue, kBlue, {1.2f, 5.0f, 0.2f});
        tags.takeLine(target, at);
        texts.push_back({Tags::kForecast, lerp(target, at, 0.5f), 0, 12,
                         "misses by " + lengthText("%.1f R\x7F", t.closestApproach - s.contactDistance, p.scene.unit), kBlue});
    }

    spinArrow(d, s.target);
    spinArrow(d, s.impactor);
    if (speed > 1e-4f) {
        const Vec3f dir = vel / speed;
        const Vec3f a = impactor + dir * float(s.impactor.radius), b = a + dir * (0.35f + 0.9f * speed);
        d.arrow(a, b, kAmber, {2.2f, 0.0f, 0.0f});
        tags.takeLine(a, b);
        texts.push_back({Tags::kArrow, b, 0, 13, speedText(speed, p.scene.unit), kAmber});
    }
    if (p.aiming) {
        d.circle(impactor, right, up, float(s.impactor.radius) * 1.28f, kAmber.withAlpha(p.pulling ? 1.0f : 0.65f),
                 {p.pulling ? 2.0f : 1.4f, 0.0f, 0.0f});
        if (p.pulling) {
            d.line(impactor, p.sling, kAmber.withAlpha(0.9f), kAmber.withAlpha(0.2f), {2.0f, 6.0f, 0.0f});
            d.circle(p.sling, right, up, 0.10f, kAmber, {1.6f, 0.0f, 0.0f}, 24);
            tags.takeLine(impactor, p.sling);
        }
    }
    for (const Text& one : texts) {
        constexpr float kSize = 10.0f;
        float x, y, depth;
        if (!d.camera().project(one.at, x, y, depth)) continue;
        const float half = 0.5f * d.textWidth(one.text, kSize), from = one.radius / d.camera().pixelSize(depth) + d.dp(one.gap);
        if (!tags.sees(x, y, half, d.dp(6))) continue;
        // Close to what it is about, or nobody could tell: rather on one of the lines than farther out.
        std::vector<Vec3f> places;
        for (const float off : {0.0f, 14.0f, 28.0f}) {
            for (const float side : {0.0f, half + d.dp(8), -half - d.dp(8), half + d.dp(22), -half - d.dp(22)})
                for (const float up : {-1.0f, 1.0f}) places.push_back({x + side, y + up * (from + d.dp(off)), 0});
            for (const float side : {1.0f, -1.0f}) places.push_back({x + side * (from + d.dp(off) + half), y, 0});
        }
        if (!tags.offer(one.which, kOnText, places, one.text, kSize, one.color, "", 3)) tags.put(places, one.text, kSize, one.color);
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
}

// How the arrow throws it, beside its tip.
void arrowText(DrawList& d, Tags& tags, const ScenePaint& p) {
    float x, y, depth;
    if (!p.building || !p.arrow || !d.camera().project(p.arrow->tip, x, y, depth)) return;
    const std::string way = wayText(p.arrow->way), fast = p.arrow->speed > 0 ? speedText(p.arrow->speed, p.scene.unit) : "";
    const std::string text = way.empty() || fast.empty() ? way + fast : way + ", " + fast;
    constexpr float kSize = 10.5f;
    const float half = 0.5f * d.textWidth(text, kSize);
    if (!tags.sees(x, y - d.dp(20), half, d.dp(6))) return;
    std::vector<Vec3f> wishes;
    for (const float off : {20.0f, 34.0f, 48.0f, 62.0f})
        for (const float side : {0.0f, half + d.dp(8), -half - d.dp(8)})
            wishes.insert(wishes.end(), {{x + side, y - d.dp(off), 0}, {x + side, y + d.dp(off), 0}});
    wishes.insert(wishes.end(), {{x + half + d.dp(16), y, 0}, {x - half - d.dp(16), y, 0}});
    if (tags.offer(Tags::kArrow, kOnText, wishes, text, kSize, kAmber)) tags.loose.back().whose = p.chosen;
    else tags.put(wishes, text, kSize, kAmber);
}

// A way ahead from where it leaves its body at `at` in the picture, or the mark that shows where a small one is. Nothing is left of
// one that never does.
std::vector<Vec3f> leaving(const DrawList& d, const Vec3f& at, std::span<const Vec3f> path, float radius, float mark) {
    float x, y, depth;
    if (path.empty() || !d.camera().project(at, x, y, depth)) return {path.begin(), path.end()};
    const Vec3f eye = d.camera().eye, ahead = d.camera().forward, body = at - eye;
    const float size = d.camera().pixelSize(depth), clear = std::max(radius, mark * size) + d.dp(4) * size;
    // From the body to there in the picture, as far away as the body is, and that times how far ahead of the eye there is.
    const auto beside = [&](const Vec3f& there) { return there * depth - body * dot(there, ahead); };
    const auto next = std::find_if(path.begin(), path.end(), [&](const Vec3f& there) {
        const float far = dot(there - eye, ahead);
        return far <= 0 || length(beside(there - eye)) > clear * far;
    });
    if (next == path.end()) return {};
    if (next == path.begin()) return {path.begin(), path.end()};
    // On that piece of the way: |from + step * t| = clear * (how far ahead of the eye it is by then).
    const Vec3f last = *(next - 1), piece = *next - last, from = beside(last - eye), step = beside(piece);
    const float far = clear * dot(last - eye, ahead), further = clear * dot(piece, ahead);
    const float a = dot(step, step) - further * further, b = dot(from, step) - far * further, c = dot(from, from) - far * far;
    std::vector<Vec3f> way{last + piece * std::clamp(-c / std::max(b + std::sqrt(std::max(b * b - a * c, 0.0f)), 1e-30f), 0.0f, 1.0f)};
    way.insert(way.end(), next, path.end());
    return way;
}

// Whether there is so little of a way that it would be a speck: not even two dashes.
bool speck(const DrawList& d, std::span<const Vec3f> way) {
    float far = 0, x, y, depth, x0 = 0, y0 = 0;
    for (const Vec3f& p : way) {
        if (!d.camera().project(p, x, y, depth)) return false;
        if (&p != &way[0]) far += std::hypot(x - x0, y - y0);
        if (far > d.dp(12)) return false;
        x0 = x, y0 = y;
    }
    return true;
}

// The same for the followed body of a scene: from it once around and back to it. The eye can be two of its radii away from it, so
// the points are the closer the nearer they are to it, and the first one is right in it.
void orbitAhead(DrawList& d, Tags& tags, const Scene& s, const SceneBody& b) {
    if (&b == &s.earth() || !b.orbit.bound || b.orbit.apoapsis > 500) return;
    const Vec3d r = toDouble(b.pos - s.earth().pos), v = toDouble(b.vel - s.earth().vel);
    const double mu = s.planetMass + b.massLunar * units::kLunarMass, a = 1 / (2 / length(r) - dot(v, v) / mu);
    const Vec3d h = cross(r, v), ev = cross(v, h) / mu - normalize(r);
    const double e = length(ev), flat = std::sqrt(std::max(0.0, 1 - e * e));
    if (!(a > 0 && flat > 0)) return;
    const Vec3d ph = e > 1e-6 ? ev / e : normalize(r), qh = normalize(cross(h, ph));
    const double now = std::atan2(dot(r, qh) / (a * flat), dot(r, ph) / a + e);
    constexpr int kHalf = 72;
    std::vector<Vec3f> way;
    for (int i = 0; i <= 2 * kHalf; ++i) {
        const double t = double(i) / kHalf, E = now + kPi * (t < 1 ? t * t : 4 * t - t * t - 2);
        way.push_back(s.earth().pos + toFloat(ph * (a * (std::cos(E) - e)) + qh * (a * flat * std::sin(E))));
    }
    for (int end = 0; end < 2; ++end) {
        way = leaving(d, b.pos, way, b.radius, d.dp(5));
        std::reverse(way.begin(), way.end());
    }
    const Color c = bodyColor(b.kind);
    d.polyline(way, {}, c.withAlpha(0.6f), c.withAlpha(0.1f), {1.2f, 7.0f, 0.9f});
    tags.takeWay(way, true);
}

// Where the bodies of a scene are going to go until two of them meet, and what happens there.
void outlook(DrawList& d, Tags& tags, const ScenePaint& p) {
    const Staging& s = *p.staging;
    const Meeting& m = s.forecast.first;
    // Where two touch, both ways end. Where a body gets torn, nobody can say how it goes on, but a little of the way back shows how
    // it swings around. And going around again and again is a scribble: once tells it all, and of two that meet far later also the
    // last time around before they do.
    const auto told = [&](size_t i) -> std::vector<std::vector<Vec3f>> {
        const Forecast& f = s.forecast;
        const double once = f.around[i], end = m.a < 0 ? f.duration : m.time + (m.touch ? 0 : 0.2 * std::min(m.time, once));
        if (int(i) != m.a && int(i) != m.b) return {f.way(i, std::min(end, once))};
        if (m.time <= 2 * once) return {f.way(i, end)};
        return {f.way(i, once), f.way(i, end, m.time - once)};
    };
    const Vec3f right = d.camera().right, up = d.camera().up;
    float x, y, depth;
    if (p.building) handles(d, tags, p);
    for (size_t i = 0; i < s.bodies.size(); ++i) {
        const Color c = bodyColor(kindOf(s.bodies[i].type));
        std::vector<std::vector<Vec3f>> ways = told(i);
        for (std::vector<Vec3f>& way : ways) {
            for (int end = 0; end < 2; ++end) {  // one that goes around comes back to where it began
                way = leaving(d, toFloat(s.bodies[i].pos), way, float(s.bodies[i].radius), d.dp(p.building ? 9.0f : 5.0f));
                std::reverse(way.begin(), way.end());
            }
            if (speck(d, way)) continue;
            const bool last = &way != &ways[0];
            d.polyline(way, {}, c.withAlpha(last ? 0.25f : 0.95f), c.withAlpha(last ? 0.95f : 0.25f), {1.8f, 8.0f, 0.35f});
            tags.takeWay(way, s.bodies[i].id == p.trackId);
        }
    }
    if (m.a < 0) return arrowText(d, tags, p);
    const BodyState &a = s.bodies[size_t(m.a)], &b = s.bodies[size_t(m.b)];
    const BodyState* hole = a.type == BodyType::Hole ? &a : b.type == BodyType::Hole ? &b : nullptr;
    const bool galaxies = s.params.galaxies();  // they never touch: there is so much room between their stars
    const std::string fast = (galaxies ? "pass each other at " : !hole ? "meet at " : m.touch ? "falls in at " : "passes at ") + speedText(m.speed, p.scene.unit);
    // Texts keep off a ring as they do off the ways.
    const auto ring = [&](const Vec3f& center, const Vec3f& u, const Vec3f& v, float r, const Color& c, float dash) {
        d.circle(center, u, v, r, c, {1.4f, dash, 0.2f}, 96);
        tags.takeWay(Ring{center, u, v, r}.way(), false);
    };
    const float torn = hole ? float(s.contactDistance) : 0, reach = float(std::min(a.radius, b.radius));
    if (torn > 0) ring(toFloat(hole->pos), {1, 0, 0}, {0, 1, 0}, torn, kRust.withAlpha(0.8f), 6.0f);
    if (!hole && !galaxies) ring(toFloat(m.at), right, up, reach, kRust.withAlpha(0.9f), 5.0f);
    arrowText(d, tags, p);
    if (torn > 0) {
        const Vec3f center = toFloat(hole->pos);
        // Its lowest place in the picture, also when one looks straight down on it, and on its near side when one sees only its edge.
        const Vec3f low = up * -1.0f - d.camera().forward * 0.05f;
        const auto beside = [&](float turn) -> std::optional<Vec3f> {
            const float facing = std::atan2(low.y, low.x) + turn;
            if (!d.camera().project(center + Vec3f{std::cos(facing), std::sin(facing), 0} * torn, x, y, depth)) return {};
            return Vec3f{x, y + d.dp(13), 0};
        };
        std::vector<Vec3f> around;
        for (const float up : {0.0f, 39.0f, -14.0f})  // below the ring, above it, or farther below
            for (int k = 0; k < 16; ++k)
                if (const std::optional<Vec3f> at = beside(Tags::turnOf(k))) around.push_back(*at - Vec3f{0, d.dp(up), 0});
        if (tags.offer(Tags::kForecast, kOnBody, around, "TORN INSIDE THIS RING", 9.5f, kRust, fast)) return;
    }
    if (!d.camera().project(toFloat(m.at), x, y, depth)) return;
    const float beside = hole || galaxies ? d.dp(16) : reach / d.camera().pixelSize(depth) + d.dp(11);
    std::vector<Vec3f> wishes;
    for (int k = 0; k < 16; ++k) wishes.push_back({x, y + (k & 1 ? -1.0f : 1.0f) * (beside + d.dp(float(14 * (k >> 1)))), 0});
    for (const BodyState* one : {&a, &b}) {  // or beyond a large star
        float bx, by, bz;
        if (!d.camera().project(toFloat(one->pos), bx, by, bz)) continue;
        const float limb = float(one->radius) / d.camera().pixelSize(bz) + d.dp(11);
        wishes.insert(wishes.end(), {{x, by + limb, 0}, {x, by - limb, 0}});
    }
    if (!tags.sees(x, y + beside, 0.5f * d.textWidth(fast, 10.0f), d.dp(6))) return;
    if (!tags.offer(Tags::kForecast, kOnText, wishes, fast, 10.0f, kRust)) tags.put(wishes, fast, 10.0f, kRust);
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
        case ClumpKind::Galaxy:
            return ordinal == kIsMilkyWay ? "MILKY WAY" : ordinal == kIsAndromeda ? "ANDROMEDA" : ordinal == kIsMilkomeda ? "MILKOMEDA"
                 : ordinal ? "GALAXY " + std::to_string(ordinal - kIsMilkomeda) : "GALAXY";
        default: return ordinal ? "CLUMP-" + std::to_string(ordinal) : "DEBRIS";
    }
}

std::vector<uint32_t> bodyOrdinals(const std::vector<Clump>& clumps, const Staging& s) {
    std::vector<uint32_t> out(clumps.size());
    uint32_t next[size_t(ClumpKind::Galaxy) + 1] = {};
    for (size_t i = 0; i < clumps.size(); ++i) {
        const BodyState* b = clumps[i].kind >= ClumpKind::Planet ? s.find(clumps[i].id) : nullptr;
        out[i] = b ? b->ordinal : ++next[size_t(clumps[i].kind)];
    }
    if (s.params.galaxies() && s.bodies.size() > 1 && clumps.size() == 1) {  // all of them have become one
        const auto was = [&](uint32_t which) { return std::any_of(s.bodies.begin(), s.bodies.end(), [&](const BodyState& b) { return b.ordinal == which; }); };
        out[0] = was(kIsMilkyWay) && was(kIsAndromeda) ? kIsMilkomeda : 0;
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
    s.gridStep = gridStep(staging);
    s.time = time;
    applyOutcome(s, o);
    s.middle = toFloat(o.middle);
    s.drift = toFloat(o.drift);
}

SceneHole holeFrom(uint32_t id, const gpu::Hole& h) {
    return {id, {h.x, h.y, h.z}, {h.vx, h.vy, h.vz}, h.horizon, h.reach, double(h.mass) + h.swallowed, {}};
}

// The same between two moments, `t` of the way from one to the other, if it is there.
std::optional<SceneHole> holeBetween(uint32_t id, const gpu::Hole& from, const gpu::Hole& to, float t, float duration) {
    const SceneHole x = holeFrom(id, from), y = holeFrom(id, to);
    if (x.mass <= 0) return {};
    if (y.mass <= 0) return t < 0.5f ? std::optional(x) : std::nullopt;
    SceneHole h = y;
    h.pos = between(x.pos, x.vel, y.pos, y.vel, t, duration);
    h.vel = speedBetween(x.pos, x.vel, y.pos, y.vel, t, duration);
    h.horizon = std::lerp(x.horizon, y.horizon, t);
    h.reach = std::lerp(x.reach, y.reach, t);
    h.mass = std::lerp(x.mass, y.mass, double(t));
    return h;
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
    if (s.unit.galaxies()) {  // so far inside each other they hardly pull as points do. It is never for long
        for (SceneBody& b : s.bodies) b.pos += b.vel * float(time);
        s.middle += s.drift * float(time);
        return;
    }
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
    const BodyState &main = *staging.find(1), *heaviest = nullptr;
    double all = 0;
    for (const BodyState& b : staging.bodies) {
        SceneBody x;
        x.id = b.id;
        x.kind = kindOf(b.type);
        x.ordinal = b.ordinal;
        x.pos = toFloat(b.pos);
        x.vel = toFloat(b.vel);
        x.radius = float(b.radius);
        x.massLunar = b.mass / units::kLunarMass;
        x.distance = length(b.pos - main.pos);
        if (b.type != BodyType::Galaxy) x.orbit = elementsFromState(b.pos - main.pos, b.vel - main.vel, main.mass + b.mass);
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
    // Holes and planets are where they are going to be played back: between the recorded moments, and after the last of them on the
    // way to where the solver is. That is up to two cycles ahead, too far to tell from there alone where they were.
    const double now = double(live.timeHi) + live.timeLo + live.holesAhead;
    const float dt = float(time - now);
    const Recorder::Bracket k = recorder.bracket(time);
    const bool known = !recorder.empty() && recorder[k.a].time <= time && (k.b != k.a || (dt <= 0 && now > recorder[k.a].time));
    addHoles(s, staging, [&](const BodyState& b, size_t i) -> std::optional<SceneHole> {
        if (known) {
            const Snapshot& from = recorder[k.a];
            if (k.b != k.a) return holeBetween(b.id, from.state.hole[i], recorder[k.b].state.hole[i], float(k.fraction), float(k.duration));
            return holeBetween(b.id, from.state.hole[i], live.hole[i], float((time - from.time) / (now - from.time)), float(now - from.time));
        }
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
    std::optional<Scene> told = fromMoments(staging, recorder, time);
    Scene s = told ? std::move(*told) : mixedFromStaging(staging, time);
    s.holes.clear();
    addHoles(s, staging, [&](const BodyState& body, size_t i) {
        return holeBetween(body.id, a.state.hole[i], b.state.hole[i], float(k.fraction), float(k.duration));
    });
    return s;
}

// The names and the other texts of a scene make room for each other. `slot`: where the place of each name is remembered. The last
// six are for whether names go without the mass, for the two rings around Earth and for those texts.
static void findPlaces(Tags& tags, const ScenePaint& p, std::vector<Label>& all, const std::vector<size_t>& slot) {
    const auto memory = [&](size_t k) { return p.labelMemory ? &(*p.labelMemory)[k] : nullptr; };
    const auto kept = [&](Tags::Which which) { return p.labelMemory ? &p.labelMemory->end()[-1 - int(which)] : nullptr; };
    constexpr int kWhose = 32;  // more than the arrow's text has places
    std::vector<std::vector<Spot>> spots;
    std::vector<size_t> at;
    const auto place = [&](bool anew) {
        bool known = !anew;
        spots.clear();
        at.clear();
        for (size_t i = 0; i < all.size(); ++i) {
            spots.push_back(all[i].spots(tags, anew ? nullptr : memory(slot[i])));
            at.push_back(all[i].pick < 0 ? Label::kPlaces : size_t(all[i].pick));
            known &= all[i].pick >= 0;
        }
        for (const Tags::Loose& l : tags.loose) {
            spots.push_back(l.spots);
            at.push_back(l.pick);
            const uint8_t* const last = kept(l.which);
            const int was = last ? *last - kWhose * l.whose : 0;
            if (anew || was < 1 || size_t(was) > l.spots.size()) continue;
            at.back() = size_t(was - 1);
            for (size_t k = 0; k < l.spots.size(); ++k) spots.back()[k].cost += k == at.back() ? 0 : 2 * kMoves;
        }
        settle(spots, at, tags.room(), known ? kMoves : 0);
    };
    place(false);
    if (p.tidy) {
        const std::vector<size_t> before = at;
        place(true);
        const auto between = [&](size_t i, size_t k, size_t j, size_t l) { return clash(spots[i][k], spots[j][l], tags.room()); };
        if (whole(spots, before, between) < whole(spots, at, between) + kTidier) at = before;
    }
    for (size_t i = 0; i < all.size(); ++i) all[i].pick = at[i] < Label::kPlaces ? int(at[i]) : -1;
    for (const Tags::Which which : {Tags::kForecast, Tags::kArrow, Tags::kOffset})
        if (uint8_t* const now = kept(which)) *now = 0;
    for (size_t i = 0; i < tags.loose.size(); ++i) {
        Tags::Loose& l = tags.loose[i];
        l.pick = at[all.size() + i];
        if (uint8_t* const now = kept(l.which)) *now = uint8_t(int(l.pick) + 1 + kWhose * l.whose);
    }
}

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
        if (const float ring = ringAround(d, s, b, bz); ring > 0)
            d.circle(b.pos, d.camera().right, d.camera().up, ring * d.camera().pixelSize(bz), bodyColor(b.kind),
                     {b.kind == ClumpKind::Hole ? 1.4f : 1.0f, 0.0f, 0.0f}, 24);
    }
    // From the ground only what is above the horizon has a name to show.
    auto hidden = [&](const SceneBody& b) {
        if (!p.grounded) return false;
        if (s.unit.galaxies()) return b.id == p.home || dot(normalize(b.pos - d.camera().eye), p.up) < 0.12f;
        const Vec3f eye = d.camera().eye - s.earth().pos, way = normalize(b.pos - d.camera().eye);
        const float along = dot(eye, way), limit = 0.97f * s.planetRadius;
        return b.kind == ClumpKind::Earth || (along < 0 && dot(eye, eye) - along * along < limit * limit);
    };
    auto memory = [&](size_t slot) { return p.labelMemory ? &(*p.labelMemory)[slot] : nullptr; };
    const size_t slots = p.labelMemory ? p.labelMemory->size() - 6 : 1;  // see findPlaces()
    const auto glide = [&](size_t slot) { return p.labelGlide ? &(*p.labelGlide)[slot] : nullptr; };
    const CameraMatrices& cam = d.camera();
    std::vector<Label> all;
    std::vector<size_t> slot;
    const auto gather = [&](bool brief) {
        float area = 0;  // of all of them, in view or not
        size_t shown = 0;
        all.clear();
        slot.clear();
        for (const SceneBody& b : s.bodies) {
            if (hidden(b) || shown++ >= 8 || !cam.project(b.pos, x, y, depth)) continue;
            const float awayFrom = b.kind == ClumpKind::Earth ? earthX + 1.0f : earthX;
            const Label one(d, tags, s, b, Vec3f{x, y, depth}, awayFrom, p.trackId == b.id && b.id > 1, brief);
            area += one.w * one.h;
            if (!tags.sees(x, y, d.dp(40), d.dp(40))) continue;
            all.push_back(one);
            slot.push_back(b.id % slots);
        }
        return area;
    };
    // Where many names have little room, on the small screen, a name has to do without the mass, and gets it back once there is
    // plenty: bodies come and go.
    uint8_t* const brief = memory(slots);
    const bool crowded = gather(false) > (brief && *brief ? 0.08f : 0.12f) * (cam.freeR - cam.freeL) * (cam.freeB - cam.freeT);
    if (crowded) gather(true);
    if (brief) *brief = crowded;
    findPlaces(tags, p, all, slot);
    tags.writeLoose();
    for (size_t i = 0; i < all.size(); ++i) {
        all[i].take(tags);
        all[i].draw(memory(slot[i]), glide(slot[i]), p.seconds);
    }
    tags.putAround(rocheRing(cam, p), (s.mixed ? "TORN WITHIN " : "ROCHE ") + lengthText("%.2f R\x7F", double(s.roche), s.unit), 9.5f, kAmber,
                   memory(slots + 1));
    tags.putAround(escapeRing(cam, p), "ESCAPE " + speedText(escapeSpeed(s.unit), s.unit), 9.5f, kBlue, memory(slots + 2));
}

void paintScene(DrawList& d, const ScenePaint& p) {
    const Scene& s = p.scene;
    if (p.labelGlide)
        for (TagGlide& t : *p.labelGlide) t.before = std::exchange(t.drawn, false);
    Tags tags(d);
    if (s.gridStep > 0) {
        if (p.grid > 0) wideGrid(d, s, p.grid);
        if (p.ring > 0 && s.roche > 0)
            fadingLine(d, 128, kAmber.withAlpha(0.6f * p.ring), 1.2f, [&](float t) {
                const float a = 2 * float(kPi) * t;
                return s.earth().pos + Vec3f{std::cos(a), std::sin(a), 0} * s.roche;
            }, [&](const Vec3f& at) { return besideHoles(s, at); });
    }
    if ((p.overlays & OVERLAY_TRAILS) && p.history) {
        trails(d, tags, p);
        if (const SceneBody* b = s.find(p.trackId)) s.mixed ? orbitAhead(d, tags, s, *b) : orbitEllipse(d, s, *b);
    }
    float x, y, depth;
    for (const SceneBody& b : s.bodies) {
        if (!d.camera().project(b.pos, x, y, depth)) continue;
        const float glow = b.kind == ClumpKind::Star ? d.dp(9) : ringAround(d, s, b, depth);  // of a far star there is more than its disc
        tags.addBody(b.id, x, y, std::max(b.radius / d.camera().pixelSize(depth), glow));
        if (const std::optional<Oval> o = ovalOf(d.camera(), s, b)) tags.addOval(b.id, *o);
    }
    for (const Ring& ring : {rocheRing(d.camera(), p), escapeRing(d.camera(), p)})  // no text stands on them
        if (ring.radius > 0) tags.takeWay(ring.way(), false);
    if (p.staging && s.mixed) outlook(d, tags, p);
    else if (p.staging) approach(d, tags, p);
    if ((p.overlays & OVERLAY_LABELS) && s.hasEarth()) {
        names(d, tags, p);
    } else {
        std::vector<Label> none;
        findPlaces(tags, p, none, {});
        tags.writeLoose();
    }
    if (p.overlays & OVERLAY_GRID) gridNumbers(d, tags, s);
}

}  // namespace theia

#include "core/motion.h"

#include <limits>
#include <utility>

#include "core/star.h"
#include "core/units.h"
#include "shared/gpu_types.h"
#include "shared/hole.h"

namespace theia {
namespace {

constexpr double kGraze = 0.5;       // sine of the angle at which what falls in hits, 30 degrees
constexpr double kDeep = 0.5;        // as near to a black hole it comes, over where that tears it: nothing stays whole there
constexpr double kClear = 1.6;       // what flies past stays so far off, over where they touch or one is torn,
constexpr double kClearHole = 6.0;   // and so many horizons
constexpr double kFleeting = 1.15;   // and is so much faster than what never comes back
constexpr double kSame = 0.004;      // places and speeds are kept with seven digits, so a way is found again only nearly
constexpr double kOutOfReach = 1.3;  // over where they touch or one is torn

struct Group {
    std::vector<int> members;
    double mass = 0;
    Vec3d pos, vel;
    int main = -1;  // its heaviest body
};

// Two of them that go by each other, and what they are together. `big` is the one with the heavier main. `by`: the body of
// either side whose motion tells how they do it.
struct Joint { size_t big, small, both; int by; };

bool has(const Group& g, int body) { return std::find(g.members.begin(), g.members.end(), body) != g.members.end(); }

struct Tree {
    std::vector<Group> groups;  // the bodies first
    std::vector<Joint> joints;  // from the inside out
    std::vector<size_t> open;   // groups that go by none yet

    explicit Tree(const std::vector<Mover>& of) : bodies(of) {
        for (size_t i = 0; i < of.size(); ++i) {
            groups.push_back({{int(i)}, of[i].mass, of[i].pos, of[i].vel, int(i)});
            open.push_back(i);
        }
    }
    size_t with(int body) const {
        return *std::find_if(open.begin(), open.end(), [&](size_t g) { return has(groups[g], body); });
    }
    bool heavier(size_t a, size_t b) const {
        const int i = groups[a].main, k = groups[b].main;
        return bodies[size_t(i)].mass > bodies[size_t(k)].mass || (bodies[size_t(i)].mass == bodies[size_t(k)].mass && i < k);
    }
    bool lighter(size_t a, size_t b) const { return bodies[size_t(groups[a].main)].mass < bodies[size_t(groups[b].main)].mass; }
    // How hard they pull on each other against all that would pull them apart, which goes by the cube of the distance.
    double hold(size_t a, size_t b) const {
        const double d = std::max(length(groups[a].pos - groups[b].pos), 1e-9);
        return (groups[a].mass + groups[b].mass) / (d * d * d);
    }
    void join(size_t a, size_t b, int by = -1) {
        Joint j{a, b, groups.size(), by};
        if (heavier(b, a)) std::swap(j.big, j.small);
        Group both = groups[j.big];
        const Group& small = groups[j.small];
        const double share = small.mass / (both.mass + small.mass);
        both.members.insert(both.members.end(), small.members.begin(), small.members.end());
        both.mass += small.mass;
        both.pos = lerp(both.pos, small.pos, share);
        both.vel = lerp(both.vel, small.vel, share);
        if (by < 0) j.by = small.main;
        groups.push_back(std::move(both));
        joints.push_back(j);
        std::replace(open.begin(), open.end(), a, j.both);
        open.erase(std::find(open.begin(), open.end(), b));
    }

private:
    const std::vector<Mover>& bodies;
};

// Those that hold each other hardest go by each other first. Two balls that fly at each other count as holding as hard as others
// would have to pull to make them miss.
Tree treeOf(const std::vector<Mover>& bodies) {
    Tree t(bodies);
    while (t.open.size() > 1) {
        double most = -1;
        size_t x = 0, y = 0;
        for (size_t i = 0; i < t.open.size(); ++i)
            for (size_t k = i + 1; k < t.open.size(); ++k) {
                const Group &a = t.groups[t.open[i]], &b = t.groups[t.open[k]];
                const Vec3d way = b.pos - a.pos, v = b.vel - a.vel;
                const double wide = bodies[size_t(a.main)].radius + bodies[size_t(b.main)].radius, left = -dot(way, v) / std::max(dot(v, v), 1e-30);
                double hold = t.hold(t.open[i], t.open[k]);
                if (left > 0 && length(way + v * left) < wide) hold = std::max(hold, 2 * wide / (length(way) * left * left));
                if (hold > most) most = hold, x = t.open[i], y = t.open[k];
            }
        t.join(x, y);
    }
    return t;
}

// Whether `i` is that body, or goes by it or by another one that does.
bool belongs(const std::vector<Motion>& motions, int i, int body) {
    while (i >= 0 && i != body) i = motions[size_t(i)].host;
    return i >= 0;
}

// Or as `motions` tell it: all that goes by a body does so before it goes by another one itself, and in the order that is told.
// Else a black hole that is brought near two stars would have one of them go by itself, as many times faster than a circle as it
// was about the other star. Only what was `moved` goes by who holds it hardest where it is now, with all that goes by it, or by all
// others as one where all of those are lighter.
Tree treeOf(const std::vector<Mover>& bodies, const std::vector<Motion>& motions, int moved = -1) {
    Tree t(bodies);
    bool looks = moved >= 0 && motions[size_t(moved)].host >= 0;
    std::vector<int> left;
    for (int i = 0; i < int(bodies.size()); ++i)
        if (motions[size_t(i)].host >= 0 && !(looks && i == moved)) left.push_back(i);
    while (!left.empty()) {
        // What goes by the one that looks comes first, then of all whose turn it is those that hold each other hardest.
        int next = -1;
        double most = -1;
        for (const int i : left) {
            const Motion& m = motions[size_t(i)];
            const auto first = [&](int k) { return motions[size_t(k)].host == i || (motions[size_t(k)].host == m.host && motions[size_t(k)].order < m.order); };
            if (std::any_of(left.begin(), left.end(), first)) continue;
            const double hold = looks && belongs(motions, i, moved) ? std::numeric_limits<double>::infinity() : t.hold(t.with(m.host), t.with(i));
            if (hold > most) most = hold, next = i;
        }
        if (looks && !belongs(motions, next, moved)) {
            const size_t it = t.with(moved);
            size_t by = it;
            for (const size_t g : t.open)
                if (g != it && !t.lighter(g, it) && t.hold(g, it) > most) most = t.hold(g, it), by = g;
            if (by != it) {
                t.join(by, it, moved);
                looks = false;
                continue;
            }
        }
        t.join(t.with(motions[size_t(next)].host), t.with(next), next);
        left.erase(std::find(left.begin(), left.end(), next));
    }
    if (looks && t.open.size() > 1) t.join(t.open[0], t.open[1], moved);
    return t;
}

// Where two bodies touch, or a black hole tears the other one, or what comes so near is lost.
double reachOf(const Mover& a, const Mover& b) {
    if (a.horizon > 0 && b.horizon > 0) return kLastOrbit * (a.horizon + b.horizon);
    return a.horizon > 0 ? b.tornAt(a) : b.horizon > 0 ? a.tornAt(b) : a.radius + b.radius;
}

// How two groups pull on each other, as if each was in its middle.
class Between {
public:
    Between(const std::vector<Mover>& bodies, const Group& a, const Group& b) : a_(bodies[size_t(a.main)]), b_(bodies[size_t(b.main)]) {
        for (const Group* g : {&a, &b}) {
            double far = 0;
            for (int i : g->members) {
                const Mover& m = bodies[size_t(i)];
                all_.push_back(&m);
                far = std::max(far, length(m.pos - g->pos));
            }
            wide_ += far;
        }
        inside_ = std::max(0.5 * std::max(a_.radius + b_.radius, kLastOrbit * (a_.horizon + b_.horizon)), 1e-9);
    }

    double circle(double d) const { return std::sqrt(pull(d) * d); }

    // What a way comes to at this distance, as in Motion. `turn`: 1 = counterclockwise, -1 = clockwise.
    Vec3d share(Way way, double d, double turn) const {
        if (way == Way::Circles) return {0, turn, 0};
        if (way == Way::Rests || way == Way::ByHand) return {};
        const double horizon = a_.horizon + b_.horizon, reach = reachOf(a_, b_);
        const bool tears = horizon > 0 && !(a_.horizon > 0 && b_.horizon > 0), falls = way == Way::Falls;
        // It swings by there, as fast as it can or so much slower that it gets nearer still.
        const double wish = !falls ? std::max(kClear * (reach + wide_), kClearHole * horizon) : tears ? std::max(kDeep * reach, kLastOrbit * horizon) : reach;
        const double at = std::min(wish, 0.9 * d), part = !falls ? 1 : tears ? std::min(kDeep * reach / at, 1.0) : kGraze;
        const double fast = falls ? 1 : kFleeting, v2 = -2 * fast * fast * depth(d), energy = 0.5 * v2 + depth(d);
        const double across = std::min(part * at * std::sqrt(std::max(2 * (energy - depth(at)), 0.0)) / d, std::sqrt(v2));
        return Vec3d{-std::sqrt(v2 - across * across), turn * across, 0} / circle(d);
    }

private:
    double pull(double d) const {  // on one of them as seen from the other
        const double r = std::max(d, inside_);
        double sum = 0;
        for (const Mover* m : all_) sum += m->mass * double(holeGrip(float(horizon(*m) / r)));
        return sum * d / (r * r * r);
    }
    double depth(double d) const {  // energy of a unit of mass there, below 0
        const double r = std::max(d, inside_);
        double sum = 0;
        for (const Mover* m : all_) sum += m->mass * double(holeDepth(float(horizon(*m) / r)));
        return sum / r - (d < r ? 0.5 * pull(r) / r * (r * r - d * d) : 0.0);
    }

    // Two holes pull each other like one that is as wide as both, see holes.glsl.
    double horizon(const Mover& m) const { return &m == &a_ || &m == &b_ ? a_.horizon + b_.horizon : m.horizon; }

    const Mover &a_, &b_;
    std::vector<const Mover*> all_;
    double wide_ = 0;    // how far both of them reach from their middles
    double inside_ = 0;  // nearer than this they are no points any more
};

Course courseOf(const std::vector<Mover>& bodies, const Group& big, const Group& small) {
    const Vec3d way = small.pos - big.pos;
    Course c;
    c.host = big.main;
    c.distance = std::max(length(way), 1e-9);
    c.circle = Between(bodies, big, small).circle(c.distance);
    c.out = c.distance > 1e-9 ? way / c.distance : Vec3d{1, 0, 0};
    c.along = normalize(cross(Vec3d{0, 0, 1}, c.out));
    if (length(c.along) < 0.5) c.along = {0, 1, 0};  // straight above it
    c.up = cross(c.out, c.along);
    return c;
}

Vec3d sideways(double turn, double distance) { return {distance * std::cos(turn), distance * std::sin(turn), 0}; }
constexpr double kGoldenTurn = 2.39996;  // one after the other finds its own direction

int heaviestOf(const std::vector<Mover>& bodies) {
    return int(std::max_element(bodies.begin(), bodies.end(), [](const Mover& a, const Mover& b) { return a.mass < b.mass; }) - bodies.begin());
}

// The body and all that circle it, and what circles those.
std::vector<char> withCompany(const std::vector<Motion>& motions, size_t body) {
    std::vector<char> along(motions.size(), 0);
    along[body] = 1;
    for (size_t round = 0; round < motions.size(); ++round)
        for (size_t i = 0; i < motions.size(); ++i)
            if (motions[i].host >= 0 && motions[i].way == Way::Circles && along[size_t(motions[i].host)]) along[i] = 1;
    return along;
}

void moveAll(std::vector<Mover>& bodies, const std::vector<char>& which, const Vec3d& by) {
    for (size_t i = 0; i < bodies.size(); ++i)
        if (which[i]) bodies[i].pos += by;
}

// Neither two balls can be in one place nor two black holes, while a hole may well be inside a ball. Those that were moved
// give way to the others as one, and then what is still in the way gives way to what is heavier.
void makeRoom(std::vector<Mover>& bodies, const std::vector<char>& moved) {
    for (const bool together : {true, false})
        for (int round = 0; round < 40; ++round) {
            bool free = true;
            for (size_t i = 0; i < bodies.size(); ++i)
                for (size_t k = 0; k < bodies.size(); ++k) {
                    const Mover &a = bodies[i], &b = bodies[k];
                    if (i == k || (a.horizon > 0) != (b.horizon > 0)) continue;
                    if (together ? !moved[i] || moved[k] : a.mass > b.mass || (a.mass == b.mass && i < k)) continue;
                    const Vec3d way = a.pos - b.pos;
                    const double d = length(way), least = 1.02 * kApart * reachOf(a, b);
                    if (d >= least) continue;
                    const Vec3d out = (d > 1e-6 ? way / d : sideways(kGoldenTurn * double(i), 1)) * (1.001 * least - d);
                    if (together) moveAll(bodies, moved, out);
                    else bodies[i].pos += out;
                    free = false;
                }
            if (free) break;
        }
}

// Far enough out to be seen as what it is before anything happens to it.
double startOf(const Mover& a, const Mover& b) {
    return std::max((a.horizon > 0 || b.horizon > 0 ? 2.0 : 3.0) * reachOf(a, b), 3.0 * std::max(a.radius, b.radius));
}

// Around the heaviest, and the heavier the nearer.
void layOut(std::vector<Mover>& bodies) {
    std::vector<size_t> order(bodies.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return bodies[a].mass > bodies[b].mass; });
    double out = 0;
    for (size_t k = 0; k < order.size(); ++k) {
        Mover& m = bodies[order[k]];
        out = k ? std::max(1.35 * out, 1.1 * startOf(bodies[order[0]], m)) : 0;
        m.pos = sideways(kGoldenTurn * double(k), out);
    }
}

// Gives them the speeds with which each does what it did, wherever they are now, and rest as a whole.
void follow(std::vector<Mover>& bodies, const Tree& t, const std::vector<Motion>& motions) {
    for (Mover& m : bodies) m.vel = {};  // as seen from the middle of the group that each is in so far
    for (const Joint& j : t.joints) {
        const Group &a = t.groups[j.big], &b = t.groups[j.small];
        const Course c = courseOf(bodies, a, b);
        const bool turned = has(a, j.by);  // it goes by the other one, but has become the heavier one of the two
        const Motion& m = motions[size_t(j.by)];
        const double turn = m.share.y < 0 ? -1 : 1;
        Vec3d v;  // of the small one as seen from the big one
        if (m.way != Way::ByHand) {
            v = c.real(Between(bodies, a, b).share(m.way, c.distance, turn)) * c.circle;
        } else if (!m.fresh && has(turned ? b : a, m.host)) {
            // Whatever else there is, by hand stays as it is about that body, and only as many times faster as a circle there is.
            const Mover &body = bodies[size_t(j.by)], &host = bodies[size_t(m.host)];
            const Course alone = courseOf(bodies, t.groups[size_t(m.host)], t.groups[size_t(j.by)]);
            v = (alone.real(m.alone) * alone.circle - body.vel + host.vel) * (turned ? -1.0 : 1.0);
        } else {
            v = c.real({m.share.x, m.share.y, turned ? -m.share.z : m.share.z}) * (m.circle > 0 ? std::min(c.circle, m.circle) : c.circle);
        }
        for (const int i : a.members) bodies[size_t(i)].vel -= v * (b.mass / (a.mass + b.mass));
        for (const int i : b.members) bodies[size_t(i)].vel += v * (a.mass / (a.mass + b.mass));
    }
}

// Of all others that are no lighter than a body and do not go by it: who holds it hardest, and how many times as hard as its host.
struct Rival { int who = -1; double hold = 0; };
Rival rivalOf(const std::vector<Mover>& bodies, const std::vector<Motion>& motions, size_t body) {
    Rival r;
    const int host = motions[body].host;
    if (host < 0) return r;
    const auto hold = [&](int i) { return (bodies[size_t(i)].mass + bodies[body].mass) / std::pow(std::max(length(bodies[size_t(i)].pos - bodies[body].pos), 1e-9), 3); };
    for (int i = 0; i < int(bodies.size()); ++i)
        if (i != host && bodies[size_t(i)].mass >= bodies[body].mass && !belongs(motions, i, int(body)) && hold(i) > r.hold) r = {i, hold(i)};
    r.hold /= hold(host);
    return r;
}

// Whether it is told to circle its host where nothing can: another one is nearer and holds it harder, or the host itself goes by one
// that is nearer to it than the body is.
bool strays(const std::vector<Mover>& bodies, const std::vector<Motion>& motions, size_t body) {
    const int host = motions[body].host;
    if (host < 0 || motions[body].way != Way::Circles) return false;
    const auto apart = [&](int a, int b) { return length(bodies[size_t(a)].pos - bodies[size_t(b)].pos); };
    const Rival r = rivalOf(bodies, motions, body);
    const int beyond = motions[size_t(host)].host;
    return (r.hold > 1 && apart(int(body), r.who) < apart(int(body), host)) || (beyond >= 0 && apart(host, beyond) < apart(int(body), host));
}

// It goes by its host before all others that do so from further out.
void takeTurn(const std::vector<Mover>& bodies, std::vector<Motion>& motions, size_t body) {
    const int host = motions[body].host;
    if (host < 0) return;
    const auto away = [&](size_t i) { return length(bodies[i].pos - bodies[size_t(host)].pos); };
    int last = 0, turn = std::numeric_limits<int>::max();
    for (size_t i = 0; i < bodies.size(); ++i) {
        last = std::max(last, motions[i].order);
        if (i != body && motions[i].host == host && away(i) > away(body)) turn = std::min(turn, motions[i].order);
    }
    for (Motion& m : motions) m.order += m.order >= turn;
    motions[body].order = std::min(turn, last + 1);
}

// Has the one that a body went by left, it goes on by hand about the next one as fast as it was, unless no finger could throw it
// like that.
void goOn(const std::vector<Mover>& bodies, std::vector<Motion>& motions, size_t body) {
    Motion& m = motions[body];
    if (m.host < 0) return;
    const Tree t(bodies);
    const Course c = courseOf(bodies, t.groups[size_t(m.host)], t.groups[body]);
    const Vec3d fast = bodies[body].vel - bodies[size_t(m.host)].vel;
    if (length(fast) > kFastest * c.circle) return;
    m.alone = c.told(fast) / c.circle;
    m.fresh = false;
}

// From now on it goes by who holds it hardest where it is.
void goOver(const std::vector<Mover>& bodies, std::vector<Motion>& motions, size_t body) {
    const Tree t = treeOf(bodies, motions, int(body));
    for (const Joint& j : t.joints) {
        Motion& m = motions[size_t(j.by)];
        m.order = int(j.both);
        if (j.by != int(body)) continue;
        m.host = t.groups[has(t.groups[j.big], int(body)) ? j.small : j.big].main;
        m.fresh = true;
    }
}

std::vector<Motion> motionsOf(const std::vector<Mover>& bodies, const Tree& t) {
    std::vector<Motion> out(bodies.size());
    for (const Joint& j : t.joints) {
        const Group &a = t.groups[j.big], &b = t.groups[j.small];
        const Course c = courseOf(bodies, a, b), alone = courseOf(bodies, t.groups[size_t(a.main)], t.groups[size_t(b.main)]);
        const Between pull(bodies, a, b);
        const auto middle = [&](const Group& g) {
            Vec3d sum;
            for (const int i : g.members) sum += bodies[size_t(i)].vel * bodies[size_t(i)].mass;
            return sum / g.mass;
        };
        Motion& m = out[size_t(b.main)];
        m.host = a.main;
        m.share = c.told(middle(b) - middle(a)) / c.circle;
        m.alone = alone.told(bodies[size_t(b.main)].vel - bodies[size_t(a.main)].vel) / alone.circle;
        m.circle = c.circle;
        m.order = int(j.both);
        for (const Way w : {Way::Rests, Way::Circles, Way::Falls, Way::Passes}) {
            const Vec3d s = pull.share(w, c.distance, m.share.y < 0 ? -1 : 1);
            if (length(m.share - s) > kSame * std::max(1.0, length(s))) continue;
            m.way = w;
            break;
        }
    }
    for (size_t i = 0; i < out.size(); ++i) out[i].rival = rivalOf(bodies, out, i).hold;
    return out;
}

// PlacedBody::told, one number for each body: who it goes by, what it does about that one, when its turn is, and whether it is
// loose. Shares and speeds are not in it, for as soon as it is known who goes by whom, places and speeds tell them.
constexpr uint32_t kHosts = kMostBodies + 1, kWays = 5, kTurns = 2 * kMostBodies;

uint32_t noted(const Motion& m) { return 1 + uint32_t(m.host + 1) + kHosts * (uint32_t(m.way) + kWays * (uint32_t(m.order) + kTurns * uint32_t(m.loose))); }

// Empty if it is not noted, or cannot be: from each body the way must lead to the one that goes by none.
std::vector<Motion> notedOf(const std::vector<PlacedBody>& bodies) {
    std::vector<Motion> out;
    for (const PlacedBody& b : bodies) {
        const uint32_t n = b.told - 1, turn = n / kHosts / kWays;
        if (!b.told || n % kHosts > bodies.size() || turn >= 2 * kTurns) return {};
        Motion m;
        m.host = int(n % kHosts) - 1;
        m.way = Way(n / kHosts % kWays);
        m.order = int(turn % kTurns);
        m.loose = turn >= kTurns;
        out.push_back(m);
    }
    int first = 0;
    for (const Motion& m : out) {
        first += m.host < 0;
        int at = m.host;
        for (size_t k = 0; at >= 0 && k < out.size(); ++k) at = out[size_t(at)].host;
        if (at >= 0) return {};
    }
    return first == 1 ? out : std::vector<Motion>{};
}

// Writes places and speeds back, around the center of mass and at rest as a whole, and notes what each does now. Returns how far
// all went with that.
Vec3d settle(ImpactParams& p, std::vector<Mover>& bodies, const Tree& t, const std::vector<Motion>& motions) {
    follow(bodies, t, motions);
    const std::vector<Motion> meant = motionsOf(bodies, t);
    double mass = 0;
    Vec3d center;
    for (const Mover& m : bodies) mass += m.mass, center += m.pos * m.mass;
    for (size_t i = 0; i < bodies.size(); ++i) {
        p.bodies[i].pos = toFloat(bodies[i].pos - center / mass);
        p.bodies[i].vel = toFloat(bodies[i].vel);
    }
    p.bodies = sanitized(p).bodies;  // nothing is faster than light
    const std::vector<Mover> now = moversOf(p);
    std::vector<Motion> left = motionsOf(now, treeOf(now, meant));
    for (size_t i = 0; i < left.size(); ++i) {
        left[i].way = meant[i].way;
        left[i].loose = motions[i].loose;
        p.bodies[i].told = noted(left[i]);
    }
    return center / -mass;
}

void arranged(std::vector<Motion>& motions) {
    for (Motion& m : motions) m.loose = false;
}

}  // namespace

std::vector<Motion> motionsOf(const std::vector<Mover>& bodies) { return motionsOf(bodies, treeOf(bodies)); }

std::vector<Motion> motionsOf(const ImpactParams& p) {
    const std::vector<Mover> bodies = moversOf(p);
    const std::vector<Motion> told = notedOf(p.bodies);
    if (told.empty()) return motionsOf(bodies);
    std::vector<Motion> out = motionsOf(bodies, treeOf(bodies, told));
    for (size_t i = 0; i < out.size(); ++i) out[i].way = told[i].way, out[i].loose = told[i].loose;
    return out;
}

Course courseOf(const std::vector<Mover>& bodies, const std::vector<Motion>& motions, size_t body) {
    const Tree t = treeOf(bodies, motions);
    for (const Joint& j : t.joints)
        if (t.groups[j.small].main == int(body)) return courseOf(bodies, t.groups[j.big], t.groups[j.small]);
    return {};
}

std::vector<Mover> moversOf(const ImpactParams& p) {
    const units::Unit unit = p.unit();
    std::vector<Mover> out;
    double mass = 0;
    Vec3d center;
    for (const PlacedBody& b : p.bodies) {
        Mover m{toDouble(b.pos), toDouble(b.vel), massOf(b, unit)};
        if (b.type == BodyType::Hole) m.horizon = horizonOf(m.mass, unit);
        else m.radius = b.type == BodyType::Star ? starRadius(m.mass) : planetRadius(b.mass) / unit.length;
        m.minor = p.stars() && b.type == BodyType::Planet;
        mass += m.mass;
        center += m.pos * m.mass;
        out.push_back(m);
    }
    for (Mover& m : out) m.pos -= center / mass;
    return out;
}

Vec3d putBody(ImpactParams& p, size_t body, const Vec3d& to) {
    std::vector<Mover> bodies = moversOf(p);
    std::vector<Motion> motions = motionsOf(p);
    const std::vector<char> along = withCompany(motions, body);
    const double far = length(to), most = 0.6 * double(kSceneReach);
    moveAll(bodies, along, (far > most ? to * (most / far) : to) - bodies[body].pos);
    makeRoom(bodies, along);
    arranged(motions);
    // Another one may have held it harder before already. So it stays with its host until it is about twice as far from it, or the
    // other one half as far.
    const auto leaves = [&](size_t i) { return rivalOf(bodies, motions, i).hold > std::max(8 * motions[i].rival, 1.0) || strays(bodies, motions, i); };
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (motions[i].host != int(body) || along[i]) continue;
        takeTurn(bodies, motions, i);  // what does not circle it stayed behind
        if (leaves(i)) goOver(bodies, motions, i), goOn(bodies, motions, i);
    }
    takeTurn(bodies, motions, body);
    if (leaves(body)) goOver(bodies, motions, body);
    return settle(p, bodies, treeOf(bodies, motions), motions);
}

void throwBody(ImpactParams& p, size_t body, const Vec3d& share) {
    std::vector<Motion> motions = motionsOf(p);
    if (motions[body].host < 0) return;
    motions[body].way = Way::ByHand;
    motions[body].share = share;
    motions[body].fresh = true;
    arranged(motions);
    std::vector<Mover> bodies = moversOf(p);
    settle(p, bodies, treeOf(bodies, motions), motions);
}

void setWay(ImpactParams& p, size_t body, Way way) {
    std::vector<Motion> motions = motionsOf(p);
    motions[body].way = way;
    std::vector<Mover> bodies = moversOf(p);
    takeTurn(bodies, motions, body);
    if (strays(bodies, motions, body)) goOver(bodies, motions, body);
    settle(p, bodies, treeOf(bodies, motions), motions);
}

Vec3d weighBody(ImpactParams& p, size_t body, float mass) {
    const std::vector<Mover> old = moversOf(p);
    const std::vector<Motion> motions = motionsOf(p);
    p.bodies[body].mass = mass;
    p.bodies = sanitized(p).bodies;
    std::vector<Mover> bodies = moversOf(p);
    const Tree t = treeOf(bodies, motions);
    for (const Joint& j : t.joints) {
        const bool heavier = has(t.groups[j.big], int(body));
        if (!heavier && !has(t.groups[j.small], int(body))) continue;
        // What goes by each other gives way as one, and both sides do, so that nothing jumps when the other one gets the heavier.
        const Group &own = t.groups[heavier ? j.big : j.small], &others = t.groups[heavier ? j.small : j.big];
        const Vec3d at = bodies[body].pos, main = bodies[size_t(others.main)].pos, out = normalize(main - at);
        const double from = length(main - at), all = own.mass + others.mass;
        double far = 0;
        if (motions[body].loose) {
            double clear = 0;  // of all of them
            for (const int k : others.members) clear = std::max(clear, length(bodies[size_t(k)].pos - main) + startOf(bodies[size_t(k)], bodies[body]));
            far = std::min(std::max(from * std::cbrt(all / (all - bodies[body].mass + old[body].mass)), clear) - from, 0.0);
        }
        for (const int k : others.members) {
            const double was = length(old[size_t(k)].pos - old[body].pos) / reachOf(old[size_t(k)], old[body]);
            const double least = std::min(was, kOutOfReach) * reachOf(bodies[size_t(k)], bodies[body]);
            const Vec3d way = bodies[size_t(k)].pos - at;
            const double ahead = dot(way, out), lacks = least * least - dot(way, way), room = ahead * ahead + lacks;
            if (ahead > 0 ? room > 0 : lacks > 0) far = std::max(far, std::sqrt(room) - ahead);
        }
        for (const int k : others.members) bodies[size_t(k)].pos += out * (far * own.mass / all);
        for (const int k : own.members) bodies[size_t(k)].pos -= out * (far * others.mass / all);
    }
    makeRoom(bodies, std::vector<char>(bodies.size(), 0));
    return settle(p, bodies, treeOf(bodies, motions), motions);
}

bool addBody(ImpactParams& p, BodyType type) {
    const auto many = [&](BodyType t) { return size_t(std::count_if(p.bodies.begin(), p.bodies.end(), [t](const PlacedBody& b) { return b.type == t; })); };
    if (p.bodies.size() >= kMostBodies || (type == BodyType::Hole && many(type) >= MAX_HOLES)) return false;
    const bool stars = p.stars();
    std::vector<Motion> motions = motionsOf(p);
    PlacedBody b{type};
    if (type == BodyType::Hole) b.mass = stars ? 1e5f : float(318 / units::kSunEarths);  // as heavy as Jupiter
    if (type == BodyType::Planet && std::any_of(p.bodies.begin(), p.bodies.end(), [](const PlacedBody& o) { return o.type == BodyType::Planet && o.mass == 1; })) b.mass = 0.5f;
    p.bodies.push_back(b);
    motions.push_back({p.bodies.size() > 1 ? 0 : -1, Way::Falls, {-1, 1, 0}});
    motions.back().loose = true;
    std::vector<Mover> bodies = moversOf(p);
    if (stars != p.stars()) {
        layOut(bodies);
        for (Motion& m : motions) m = {0, Way::Circles, {0, 1, 0}}, m.loose = true;
        settle(p, bodies, treeOf(bodies), motions);
        return true;
    }
    if (bodies.size() > 1) {
        const std::vector<Mover> others(bodies.begin(), bodies.end() - 1);
        Mover& fresh = bodies.back();
        const Mover& main = others[size_t(heaviestOf(others))];
        double start = 0;
        for (const Mover& o : others) start = std::max(start, startOf(o, fresh));
        for (int round = 0; round < 60; ++round) {
            fresh.pos = main.pos + sideways(kGoldenTurn * double(others.size() - 1 + size_t(round)), start * (1 + 0.1 * round));
            if (std::none_of(others.begin(), others.end(), [&](const Mover& o) { return length(o.pos - fresh.pos) < kOutOfReach * reachOf(o, fresh); })) break;
        }
        goOver(bodies, motions, others.size());
    }
    settle(p, bodies, treeOf(bodies, motions), motions);
    return true;
}

bool removeBody(ImpactParams& p, size_t body) {
    ImpactParams left = p;
    left.bodies.erase(left.bodies.begin() + ptrdiff_t(body));
    left.bodies = sanitized(left).bodies;
    if (!left.scene()) return false;
    // What went by it goes by the one that it went by itself, or else by the heaviest of them.
    const std::vector<Mover> old = moversOf(p);
    std::vector<Motion> motions = motionsOf(p);
    int heir = motions[body].host;
    if (heir < 0)
        for (int i = 0; i < int(old.size()); ++i)
            if (motions[size_t(i)].host == int(body) && (heir < 0 || old[size_t(i)].mass > old[size_t(heir)].mass)) heir = i;
    for (int i = 0; i < int(old.size()); ++i)
        if (Motion& m = motions[size_t(i)]; m.host == int(body)) m.host = i == heir ? -1 : heir, m.fresh = true;
    motions.erase(motions.begin() + ptrdiff_t(body));
    for (Motion& m : motions) m.host -= m.host > int(body);
    std::vector<Mover> bodies = moversOf(left);
    const bool anew = left.stars() != p.stars();
    if (anew) {
        layOut(bodies);
        for (Motion& m : motions) m.circle = 0, m.fresh = m.loose = true;  // it counts in another unit
    }
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (!motions[i].fresh) continue;
        takeTurn(bodies, motions, i);
        if (!anew) goOn(bodies, motions, i);
    }
    settle(left, bodies, anew ? treeOf(bodies) : treeOf(bodies, motions), motions);
    p = left;
    return true;
}

}  // namespace theia

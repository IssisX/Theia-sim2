#include "core/galaxy_watch.h"

#include "core/units.h"
#include "shared/galaxy.h"

namespace theia {
namespace {

constexpr double kOnePlace = 0.15, kForSoLong = 1.0;  // nuclei this close to each other, all the time for so long, are one
constexpr double kSeenAsPass = 3.0;   // times the sum of both radii: farther apart nobody would say that they pass each other
constexpr double kCameFrom = 1.3;     // times as far away they have to have been
constexpr double kReach = 6.5;        // lengths of the disc: what is farther out is in a tail. At first nothing is
constexpr double kMost = 0.92;        // of all that shines is to be in the picture

// How deep the pull of a galaxy is, that far from its middle: a ball whose density falls off after Hernquist 1990, up to
// where its particles end.
double depth(double mass, double length, double r) {
    constexpr double kEnd = 12;
    if (r >= kEnd * length) return mass / r;
    const double whole = mass * (1 + kEnd) * (1 + kEnd) / (kEnd * kEnd);
    return whole * (1 / (r + length) - 1 / ((1 + kEnd) * length)) + mass / (kEnd * length);
}

}  // namespace

void GalaxyWatch::reset(const Staging& scene, std::span<const uint32_t> material) {
    material_.assign(material.begin(), material.end());
    each_ = scene.split.mass;
    all_.clear();
    for (const BodyState& b : scene.bodies) {
        const GalaxyModel model = galaxyOf(b.mass);
        One g{b.id, b.mass, b.radius, model.disc.length, model.dark.length, {}, b.pos, b.vel, all_.size()};
        all_.push_back(std::move(g));
    }
    for (uint32_t i = 0; i < material_.size(); ++i)
        if ((material_[i] & 3u) == GALAXY_BULGE) all_[std::min(size_t(material_[i] >> GALAXY_WHICH), all_.size() - 1)].core.push_back(i);
    pairs_.clear();
    for (size_t b = 0; b < all_.size(); ++b)
        for (size_t a = 0; a < b; ++a) pairs_.push_back({a, b});
    ready_.clear();
    lastTime_ = 0;
}

void GalaxyWatch::restore(double time, std::span<const uint8_t> membership, const Analysis& then) {
    for (size_t k = 0; k < all_.size(); ++k) {
        One& g = all_[k];
        const size_t slot = g.core.empty() || g.core[0] >= membership.size() ? 0 : membership[g.core[0]];
        if (slot == 0 || slot > then.clumps.size()) continue;
        const Clump& c = then.clumps[slot - 1];
        g.pos = c.pos;
        g.vel = c.vel;
        for (size_t m = 0; m < all_.size(); ++m)
            if (all_[m].id == c.id) g.in = m;
    }
    for (Pair& p : pairs_) {
        const One &a = all_[p.a], &b = all_[p.b];
        p.done = a.in == b.in || a.in != p.a || b.in != p.b;
        p.way = b.pos - a.pos;
        p.speed = b.vel - a.vel;
        p.farthest = length(p.way);
        p.together = p.farthest < kOnePlace ? time : -1;
        p.seen = true;
    }
    lastTime_ = time;
}

// The densest place of its bulge: closer and closer around the middle of what is there.
void GalaxyWatch::findNucleus(One& g, const ParticleFrame& f) {
    if (g.core.empty()) return;
    std::vector<float> at(g.core.size());
    const auto middle = [&](auto axis) {
        for (size_t i = 0; i < at.size(); ++i) at[i] = axis(f.pos[g.core[i]]);
        std::nth_element(at.begin(), at.begin() + std::ptrdiff_t(at.size() / 2), at.end());
        return double(at[at.size() / 2]);
    };
    Vec3d pos{middle([](const Vec3f& v) { return v.x; }), middle([](const Vec3f& v) { return v.y; }), middle([](const Vec3f& v) { return v.z; })}, vel = g.vel;
    for (const double wide : {1.0, 0.6, 0.4, 0.25, 0.15, 0.1}) {
        Vec3d sum, going;
        uint32_t count = 0;
        for (const uint32_t i : g.core) {
            const Vec3d p = toDouble(f.pos[i]), off = p - pos;
            if (dot(off, off) > wide * wide) continue;
            sum += p;
            going += toDouble(f.vel[i]);
            ++count;
        }
        if (count < 24) break;
        pos = sum / double(count);
        vel = going / double(count);
    }
    g.pos = pos;
    g.vel = vel;
}

// Whose nuclei stay in one place are one from then on, and the heavier one gives it its name.
void GalaxyWatch::join(double time) {
    for (Pair& p : pairs_) {
        const size_t a = all_[p.a].in, b = all_[p.b].in;
        if (p.done || a == b) {
            p.done = true;
            continue;
        }
        if (length(all_[p.a].pos - all_[p.b].pos) > kOnePlace) {
            p.together = -1;
            continue;
        }
        if (p.together < 0) p.together = time;
        if (time - p.together < kForSoLong) continue;
        const size_t wins = all_[a].id == 1 || (all_[b].id != 1 && all_[a].mass >= all_[b].mass) ? a : b, loses = a + b - wins;
        for (One& g : all_)
            if (g.in == loses) g.in = wins;
        p.done = true;
        ready_.push_back({ImpactEvent::Type::Recollision, p.together, 0, all_[loses].mass / units::kLunarMass, toFloat(all_[wins].pos)});
    }
}

void GalaxyWatch::analyze(double time, const ParticleFrame& f, Analysis& out) {
    const size_t n = f.size();
    for (One& g : all_) findNucleus(g, f);
    join(time);

    // As the picture wants them: the heaviest one first, then the others by mass.
    std::vector<size_t> who;
    for (size_t k = 0; k < all_.size(); ++k)
        if (all_[k].in == k) who.push_back(k);
    std::stable_sort(who.begin(), who.end(), [&](size_t a, size_t b) { return std::pair{all_[a].id != 1, -all_[a].mass} < std::pair{all_[b].id != 1, -all_[b].mass}; });
    std::vector<uint8_t> slot(all_.size());
    for (size_t k = 0; k < all_.size(); ++k) slot[k] = uint8_t(std::find(who.begin(), who.end(), all_[k].in) - who.begin() + 1);
    out.clumps.clear();
    for (const size_t k : who) {
        Clump c;
        c.id = all_[k].id;
        c.kind = ClumpKind::Galaxy;
        c.pos = all_[k].pos;
        c.vel = all_[k].vel;
        c.radius = all_[k].radius;
        out.clumps.push_back(c);
    }
    out.membership.resize(n);
    Vec3d middle, drift;
    double shines = 0, whole = 0, leaving = 0;
    far_.clear();
    for (size_t i = 0; i < n; ++i) {
        const uint32_t part = material_[i] & 3u, from = std::min(material_[i] >> GALAXY_WHICH, uint32_t(all_.size() - 1));
        const double mass = each_[part == GALAXY_GAS ? 0 : part == GALAXY_DARK ? 2 : 1];
        out.membership[i] = slot[from];
        Clump& c = out.clumps[slot[from] - 1u];
        ++c.count;
        c.mass += mass;
        if (part == GALAXY_DARK) continue;
        const Vec3d p = toDouble(f.pos[i]), v = toDouble(f.vel[i]);
        middle += p * mass;
        drift += v * mass;
        shines += mass;
        double deep = 0;
        bool in = false;
        for (const One& g : all_) {
            const double d = length(p - g.pos);
            in |= d < kReach * g.disc;
            deep += depth(g.mass, g.dark, d);
        }
        if (in) whole += mass;
        else if (0.5 * dot(v, v) > deep) leaving += mass;
    }
    for (Clump& c : out.clumps)
        if (&c != &out.clumps.front()) c.distance = length(c.pos - out.clumps.front().pos);

    Outcome& o = out.outcome;
    o = {};
    const Clump& main = out.clumps.front();
    o.planetMass = main.mass;
    o.planetRadius = main.radius;
    o.escapeSpeed = std::sqrt(2 * depth(main.mass, all_[who[0]].dark, 0));
    if (shines <= 0) return;
    o.wholePercent = 100 * whole / shines;
    o.escapingPercent = 100 * leaving / shines;
    o.diskMassLunar = (shines - whole - leaving) / units::kLunarMass;
    o.middle = middle / shines;
    o.drift = drift / shines;
    // Where there is something to look at: all galaxies, and most of what they have thrown out.
    double seen = 0;
    for (size_t i = 0; i < n; ++i)
        if (const uint32_t part = material_[i] & 3u; part != GALAXY_DARK)
            far_.push_back({length(f.pos[i] - toFloat(o.middle)), float(each_[part == GALAXY_GAS ? 0 : 1])});
    std::sort(far_.begin(), far_.end());
    for (const auto& [far, mass] : far_) {
        o.extent = double(far);
        if ((seen += double(mass)) >= kMost * shines) break;
    }
    for (const Clump& c : out.clumps) o.extent = std::max(o.extent, length(c.pos - o.middle) + c.radius);
}

bool GalaxyWatch::feed(double time, const Analysis&, ImpactEvent& event) {
    for (Pair& p : pairs_) {
        if (p.done) continue;
        const One &a = all_[p.a], &b = all_[p.b];
        const Vec3d way = b.pos - a.pos, speed = b.vel - a.vel;
        const double apart = length(way), before = length(p.way), was = dot(p.way, p.speed), now = dot(way, speed);
        p.farthest = std::max(p.farthest, apart);
        if (p.seen && was < 0 && now >= 0) {
            const double t = was / (was - now), closest = std::min({apart, before, length(lerp(p.way, way, t))});
            if (closest < kSeenAsPass * (a.radius + b.radius) && p.farthest > kCameFrom * closest)
                ready_.push_back({ImpactEvent::Type::Flyby, std::lerp(lastTime_, time, t), 0, std::min(a.mass, b.mass) / units::kLunarMass, toFloat((a.pos + b.pos) * 0.5)});
            p.farthest = apart;
        }
        p.way = way;
        p.speed = speed;
        p.seen = true;
    }
    lastTime_ = time;
    if (ready_.empty()) return false;
    event = ready_.front();
    ready_.pop_front();
    return true;
}

}  // namespace theia

#include "core/analysis.h"

#include <numeric>
#include <utility>

#include "core/materials.h"
#include "core/rock.h"
#include "core/units.h"

namespace theia {
namespace {

constexpr uint32_t kMinMembers = 12;
constexpr double kMinClumpLunar = 0.1;  // smaller pieces are debris, however many particles they have
constexpr double kRocheMoonDensity = 3300.0 / units::kDensityKgM3;
constexpr double kMinEventMassLunar = 0.2;
constexpr float kFarewell = 10.0f;   // R_earth; the camera follows escaping matter this far
constexpr double kContactGap = 0.8;  // R_earth; farther out, a vanished clump dispersed instead of hitting

}  // namespace

float particleTempK(const MaterialSet& set, uint32_t material, float rho, float u, bool measuredRock) {
    if (measuredRock) return rockStateOf(int(material & 1u), rho, u).tempK;
    const int m = int(material & 1u);
    return temperatureK(set.mat[size_t(m)], rho, u - set.coldEnergy(m, rho));
}

void ClumpFinder::reset(std::span<const uint32_t> material, float particleMass, bool measuredRock, bool small) {
    measuredRock_ = measuredRock;
    material_.assign(material.begin(), material.end());
    set_ = &materials(small);
    mass_ = particleMass;
    separated_ = incoming_ = true;
    prevMembership_.clear();
    prevIds_.clear();
}

void ClumpFinder::restore(std::span<const uint8_t> membership, std::span<const Clump> clumps) {
    prevMembership_.assign(membership.begin(), membership.end());
    prevIds_.clear();
    separated_ = incoming_ = false;
    for (const Clump& c : clumps) {
        prevIds_.push_back(c.id);
        separated_ = separated_ || c.kind == ClumpKind::Impactor;
        incoming_ = incoming_ || c.incoming;
    }
}

uint32_t ClumpFinder::find(uint32_t i) {
    while (parent_[i] != i) {
        parent_[i] = parent_[parent_[i]];
        i = parent_[i];
    }
    return i;
}

// Friends-of-friends over condensed particles. The cells of the grid are one linking length wide, so
// friends share a cell or sit in neighboring ones. Inside a body nearly every cell hangs together, and
// with its neighbors too: one comparison then stands for all pairs between them.
void ClumpFinder::link(const ParticleFrame& f, float linkLength) {
    constexpr uint32_t kNone = ~0u;
    const uint32_t n = uint32_t(f.size());
    const MaterialSet& set = *set_;
    const float inv = 1.0f / linkLength, link2 = linkLength * linkLength;

    // Neighboring cells land next to each other in the table, which keeps them close in memory.
    uint32_t bits = 10;
    while ((1u << bits) < 2 * n) ++bits;
    const uint32_t bx = (bits + 2) / 3, by = (bits + 1) / 3, bz = bits / 3, mask = (1u << bits) - 1;
    table_.assign(size_t(mask) + 1, kNone);
    cells_.clear();
    const auto low = [](int32_t v, uint32_t count) { return uint32_t(v) & ((1u << count) - 1); };
    const auto lookUp = [&](int32_t x, int32_t y, int32_t z) -> uint32_t& {
        uint32_t s = low(x, bx) | low(y, by) << bx | low(z, bz) << (bx + by);
        while (table_[s] != kNone) {
            const Cell& c = cells_[table_[s]];
            if (c.x == x && c.y == y && c.z == z) break;
            s = (s + 0x9E3779B1u) & mask;
        }
        return table_[s];
    };

    parent_.resize(n);
    std::iota(parent_.begin(), parent_.end(), 0u);
    cellOf_.assign(n, kNone);
    for (uint32_t i = 0; i < n; ++i) {
        if (f.rho[i] < 0.4f * set.mat[material_[i] & 1u].rho0) continue;  // gas and spray are not clumps
        const auto cell = [inv](float v) { return int32_t(std::floor(v * inv)); };
        const int32_t x = cell(f.pos[i].x), y = cell(f.pos[i].y), z = cell(f.pos[i].z);
        uint32_t& c = lookUp(x, y, z);
        if (c == kNone) {
            c = uint32_t(cells_.size());
            cells_.push_back({x, y, z, 0, 0, true});
        }
        cellOf_[i] = c;
        ++cells_[c].count;
    }
    uint32_t total = 0;
    for (Cell& c : cells_) {
        c.first = total;
        total += std::exchange(c.count, 0);
    }
    items_.resize(total);
    for (uint32_t i = 0; i < n; ++i) {
        if (cellOf_[i] == kNone) continue;
        Cell& c = cells_[cellOf_[i]];
        items_[c.first + c.count++] = {f.pos[i], i};
    }

    const auto join = [&](const Item& a, const Item& b) {
        const Vec3f d = a.pos - b.pos;
        if (dot(d, d) >= link2) return false;
        const uint32_t p = find(a.particle), q = find(b.particle);
        if (p != q) parent_[std::max(p, q)] = std::min(p, q);  // lowest index wins: deterministic
        return true;
    };
    for (Cell& c : cells_) {
        const Item* own = &items_[c.first];
        for (uint32_t a = 1; a < c.count; ++a)
            for (uint32_t b = 0; b < a; ++b) join(own[a], own[b]);
        for (uint32_t a = 1; a < c.count; ++a) c.whole = c.whole && find(own[a].particle) == find(own[0].particle);
    }
    for (const Cell& c : cells_)
        for (int k = 14; k < 27; ++k) {  // the half of the 26 neighbors that comes after this cell
            const uint32_t other = lookUp(c.x + k % 3 - 1, c.y + k / 3 % 3 - 1, c.z + k / 9 - 1);
            if (other == kNone) continue;
            const Cell& o = cells_[other];
            const Item *own = &items_[c.first], *theirs = &items_[o.first];
            const bool one = c.whole && o.whole;
            bool done = one && find(own[0].particle) == find(theirs[0].particle);
            for (uint32_t a = 0; a < c.count && !done; ++a)
                for (uint32_t b = 0; b < o.count && !done; ++b) done = join(own[a], theirs[b]) && one;
        }
}

void ClumpFinder::analyze(const ParticleFrame& f, Analysis& out) {
    const uint32_t n = uint32_t(f.size());
    const MaterialSet& set = *set_;
    link(f, 1.75f * std::cbrt(mass_ / set.mat[kSilicate].rho0));

    // Collect groups large enough to be meaningful.
    std::vector<uint32_t> count(n, 0);
    for (uint32_t i = 0; i < n; ++i)
        if (cellOf_[i] != ~0u) ++count[find(i)];
    struct Group { uint32_t root, count; };
    std::vector<Group> groups;
    const uint32_t least = std::max(kMinMembers, uint32_t(std::ceil(kMinClumpLunar * units::kLunarMass / mass_)));
    for (uint32_t i = 0; i < n; ++i)
        if (count[i] >= least) groups.push_back({i, count[i]});
    std::sort(groups.begin(), groups.end(),
              [](const Group& a, const Group& b) { return a.count != b.count ? a.count > b.count : a.root < b.root; });
    if (groups.size() > kMaxClumps) groups.resize(kMaxClumps);

    std::vector<uint8_t> slotOf(n, 0);
    for (size_t g = 0; g < groups.size(); ++g) slotOf[groups[g].root] = uint8_t(g + 1);
    out.membership.assign(n, 0);
    out.clumps.assign(groups.size(), {});
    std::vector<double> volume(groups.size(), 0.0);
    temps_.resize(n);
    double totalMass = 0;
    for (uint32_t i = 0; i < n; ++i) {
        temps_[i] = particleTempK(set, material_[i], f.rho[i], f.u[i], measuredRock_);
        totalMass += mass_;
        const uint8_t slot = cellOf_[i] != ~0u ? slotOf[find(i)] : 0;
        out.membership[i] = slot;
        if (!slot) continue;
        Clump& c = out.clumps[slot - 1u];
        ++c.count;
        c.pos += toDouble(f.pos[i]) * double(mass_);
        c.vel += toDouble(f.vel[i]) * double(mass_);
        c.mass += mass_;
        c.ironFraction += (material_[i] & 1u) ? mass_ : 0.0f;
        c.meanTempK += double(temps_[i]) * mass_;
        volume[slot - 1u] += mass_ / f.rho[i];
    }
    for (size_t g = 0; g < out.clumps.size(); ++g) {
        Clump& c = out.clumps[g];
        c.pos = c.pos / c.mass;
        c.vel = c.vel / c.mass;
        c.ironFraction /= c.mass;
        c.meanTempK /= c.mass;
        c.radius = std::cbrt(3.0 * volume[g] / (4.0 * kPi));
    }

    Outcome& o = out.outcome;
    o = {};
    // Hottest 0.1 % of the mass: a single runaway particle cannot set the headline number.
    std::vector<float>& t = temps_;
    const size_t rank = n - 1 - n / 1000;
    std::nth_element(t.begin(), t.begin() + std::ptrdiff_t(rank), t.end());
    o.peakTempK = t[rank];
    if (out.clumps.empty()) {
        prevMembership_ = out.membership;
        prevIds_.clear();
        return;
    }

    Clump& earth = out.clumps[0];
    // Equatorial extent: 98th percentile of member distance from the center.
    std::vector<float> radii;
    radii.reserve(earth.count);
    const Vec3f ec = toFloat(earth.pos);
    for (uint32_t i = 0; i < n; ++i)
        if (out.membership[i] == 1) radii.push_back(length(f.pos[i] - ec));
    const size_t r98 = size_t(double(radii.size() - 1) * 0.98);
    std::nth_element(radii.begin(), radii.begin() + std::ptrdiff_t(r98), radii.end());
    o.planetRadius = radii[r98];

    // Persistent identities: inherit the id that most members carried in the previous snapshot.
    std::vector<uint32_t> ids(out.clumps.size(), 0);
    std::vector<bool> used(256, false);
    ids[0] = 1;
    used[1] = true;
    if (!prevMembership_.empty()) {
        for (size_t g = 1; g < out.clumps.size(); ++g) {
            std::array<uint32_t, kMaxClumps + 1> votes{};
            for (uint32_t i = 0; i < n; ++i)
                if (out.membership[i] == g + 1) ++votes[prevMembership_[i]];
            size_t best = 0;
            for (size_t s = 1; s <= kMaxClumps; ++s)
                if (votes[s] > votes[best] || best == 0) best = votes[s] ? s : best;
            if (best && best <= prevIds_.size() && votes[best] * 3 > out.clumps[g].count) {
                const uint32_t id = prevIds_[best - 1];
                if (id < used.size() && !used[id]) {
                    ids[g] = id;
                    used[id] = true;
                }
            }
        }
    }
    // id 2 is reserved for the intact impactor before first contact.
    if (separated_ && out.clumps.size() > 1 && ids[1] == 0 && out.clumps[1].mass > 0.01) {
        ids[1] = 2;
        used[2] = true;
    }
    if (separated_ && !used[2]) separated_ = false;
    used[2] = true;
    // A new body must not take over the id of one that vanished in this very snapshot: the event
    // detector would see it as still alive and miss the collision.
    for (uint32_t id : prevIds_)
        if (id < used.size()) used[id] = true;
    for (size_t g = 1; g < ids.size(); ++g) {
        if (ids[g]) continue;
        uint32_t id = 3;
        while (id < used.size() - 1 && used[id]) ++id;
        ids[g] = id;
        used[id] = true;
    }

    // A body has to clear the planet with its own surface, or it will merge at its next pass.
    const auto closest = [](const Clump& c) { return c.orbit.periapsis - c.radius; };

    // Theia on its way in is neither disk nor escaping nor part of Earth. When it flies away on a path that
    // does not lead back into the planet, it has missed, and from then on it counts like any other body.
    incoming_ = incoming_ && separated_ && ids.size() > 1 && ids[1] == 2;
    if (incoming_) {
        Clump& theia = out.clumps[1];
        const Vec3d r = theia.pos - earth.pos, v = theia.vel - earth.vel;
        theia.orbit = elementsFromState(r, v, earth.mass + theia.mass);
        incoming_ = dot(r, v) <= 0 || (theia.orbit.bound && closest(theia) <= o.planetRadius);
        theia.incoming = incoming_;
    }

    // Mass budget after Canup et al. (2001): matter whose periapsis clears the planet is disk,
    // unbound matter escapes, the rest falls back; iterate because fallback changes the mass.
    o.planetMass = earth.mass;
    double disk = 0, diskIron = 0, escaping = 0;
    std::vector<uint8_t> leaving(n, 0);
    for (int pass = 0; pass < 4; ++pass) {
        double fallback = 0;
        disk = diskIron = escaping = 0;
        for (size_t g = 1; g < out.clumps.size(); ++g) {
            Clump& c = out.clumps[g];
            c.orbit = elementsFromState(c.pos - earth.pos, c.vel - earth.vel, o.planetMass + c.mass);
            c.distance = length(c.pos - earth.pos);
        }
        for (uint32_t i = 0; i < n; ++i) {
            const uint8_t slot = out.membership[i];
            if (slot == 1 || (slot == 2 && incoming_)) continue;
            bool bound;
            double periapsis;
            if (slot) {
                bound = out.clumps[slot - 1u].orbit.bound;
                periapsis = closest(out.clumps[slot - 1u]);
            } else {
                const OrbitalElements e =
                    elementsFromState(toDouble(f.pos[i]) - earth.pos, toDouble(f.vel[i]) - earth.vel, o.planetMass);
                bound = e.bound;
                periapsis = e.periapsis;
            }
            leaving[i] = !bound;
            if (!bound) escaping += mass_;
            else if (periapsis > o.planetRadius) {
                disk += mass_;
                diskIron += (material_[i] & 1u) ? mass_ : 0.0f;
            } else fallback += mass_;
        }
        const double updated = earth.mass + fallback;
        if (std::abs(updated - o.planetMass) < 1e-6) break;
        o.planetMass = updated;
    }
    const double planetDensity = o.planetMass / (4.0 / 3.0 * kPi * std::pow(o.planetRadius, 3));
    o.rocheLimit = 2.456 * o.planetRadius * std::cbrt(planetDensity / kRocheMoonDensity);
    o.diskMassLunar = disk / units::kLunarMass;
    o.diskIronFraction = disk > 0 ? diskIron / disk : 0;
    o.escapingPercent = totalMass > 0 ? 100.0 * escaping / totalMass : 0;
    o.escapeSpeed = std::sqrt(2.0 * o.planetMass / o.planetRadius);

    radii.clear();
    for (uint32_t i = 0; i < n; ++i) {
        const float d = length(f.pos[i] - ec);
        if (!leaving[i] || d < kFarewell) radii.push_back(d);
    }
    const size_t outer = size_t(double(radii.size() - 1) * 0.994);
    std::nth_element(radii.begin(), radii.begin() + std::ptrdiff_t(outer), radii.end());
    o.extent = radii[outer];

    double seeds = 0;
    for (size_t g = 0; g < out.clumps.size(); ++g) {
        Clump& c = out.clumps[g];
        c.id = ids[g];
        if (g == 0) {
            c.kind = ClumpKind::Earth;
            continue;
        }
        if (c.id == 2 && separated_) c.kind = ClumpKind::Impactor;
        else if (!c.orbit.bound) c.kind = ClumpKind::Escaping;
        else if (c.distance > o.rocheLimit && closest(c) > o.planetRadius) c.kind = ClumpKind::MoonSeed;
        else c.kind = ClumpKind::Clump;
        if (c.kind == ClumpKind::MoonSeed) seeds += c.mass;
    }
    o.moonSeedMassLunar = seeds / units::kLunarMass;
    prevMembership_ = out.membership;
    prevIds_ = std::move(ids);
}

void EventDetector::reset() { *this = {}; }

void EventDetector::restore(double time, double dissipated, const Analysis& a) {
    reset();
    have_ = true;
    lastTime_ = time;
    lastDissipated_ = dissipated;
    track(a);
    impactSeen_ = std::none_of(previous_.begin(), previous_.end(), [](const Tracked& t) { return t.impactor; });
}

void EventDetector::track(const Analysis& a) {
    previous_.clear();
    for (const Clump& c : a.clumps)
        if (c.kind != ClumpKind::Earth)
            previous_.push_back({c.id, c.mass, c.distance - c.radius - a.outcome.planetRadius, c.kind == ClumpKind::Impactor});
}

bool EventDetector::feed(double time, double dissipated, const Vec3f& center, const Analysis& a, ImpactEvent& event) {
    const double power = have_ && time > lastTime_ ? (dissipated - lastDissipated_) / (time - lastTime_) : 0.0;
    have_ = true;
    lastTime_ = time;
    lastDissipated_ = dissipated;

    // A body that was separate in the previous snapshot and is gone now has hit something.
    for (const Tracked& t : previous_) {
        const bool alive = std::any_of(a.clumps.begin(), a.clumps.end(), [&](const Clump& c) { return c.id == t.id; });
        if (alive || active_ || t.mass / units::kLunarMass < kMinEventMassLunar || t.gap > kContactGap) continue;
        if (!impactSeen_ && !t.impactor) continue;
        active_ = true;
        pending_ = {};
        pending_.type = t.impactor ? ImpactEvent::Type::PeakImpact : ImpactEvent::Type::Recollision;
        pending_.massLunar = t.mass / units::kLunarMass;
        pending_.time = time;
        pending_.position = center;
    }
    track(a);

    if (!active_) return false;
    if (power >= pending_.power) {
        pending_.power = power;
        pending_.time = time;
        pending_.position = center;
        return false;
    }
    if (power > 0.75 * pending_.power) return false;
    active_ = false;
    impactSeen_ = true;
    event = pending_;
    return true;
}

}  // namespace theia

#include "core/analysis.h"

#include <numeric>

#include "core/materials.h"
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

float particleTempK(uint32_t material, float rho, float u) {
    const MaterialSet& set = materials();
    const int m = int(material & 1u);
    return temperatureK(set.mat[size_t(m)], rho, u - set.coldEnergy(m, rho));
}

void ClumpFinder::reset(std::span<const uint32_t> material, float particleMass) {
    material_.assign(material.begin(), material.end());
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

// Friends-of-friends over condensed particles, using a hashed uniform grid.
void ClumpFinder::link(const ParticleFrame& f, float linkLength) {
    const uint32_t n = uint32_t(f.size());
    const MaterialSet& set = materials();
    constexpr uint32_t kNone = ~0u;
    uint32_t buckets = 1024;
    while (buckets < n) buckets *= 2;
    const float inv = 1.0f / linkLength;
    auto cell = [inv](float x) { return int32_t(std::floor(x * inv)); };
    auto hash = [buckets](int32_t x, int32_t y, int32_t z) {
        return (uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u ^ uint32_t(z) * 83492791u) & (buckets - 1);
    };
    parent_.resize(n);
    std::iota(parent_.begin(), parent_.end(), 0u);
    cellOf_.assign(n, kNone);
    cellStart_.assign(buckets + 1, 0);
    for (uint32_t i = 0; i < n; ++i) {
        if (f.rho[i] < 0.4f * set.mat[material_[i] & 1u].rho0) continue;  // gas and spray are not clumps
        cellOf_[i] = hash(cell(f.pos[i].x), cell(f.pos[i].y), cell(f.pos[i].z));
        ++cellStart_[cellOf_[i] + 1];
    }
    for (uint32_t b = 0; b < buckets; ++b) cellStart_[b + 1] += cellStart_[b];
    cellItems_.resize(cellStart_[buckets]);
    std::vector<uint32_t> fill(cellStart_.begin(), cellStart_.end() - 1);
    for (uint32_t i = 0; i < n; ++i)
        if (cellOf_[i] != kNone) cellItems_[fill[cellOf_[i]]++] = i;

    const float link2 = linkLength * linkLength;
    for (uint32_t i = 0; i < n; ++i) {
        if (cellOf_[i] == kNone) continue;
        const int32_t cx = cell(f.pos[i].x), cy = cell(f.pos[i].y), cz = cell(f.pos[i].z);
        for (int32_t dz = -1; dz <= 1; ++dz)
            for (int32_t dy = -1; dy <= 1; ++dy)
                for (int32_t dx = -1; dx <= 1; ++dx) {
                    const uint32_t b = hash(cx + dx, cy + dy, cz + dz);
                    for (uint32_t k = cellStart_[b]; k < cellStart_[b + 1]; ++k) {
                        const uint32_t j = cellItems_[k];
                        if (j <= i) continue;
                        const Vec3f d = f.pos[i] - f.pos[j];
                        if (dot(d, d) >= link2) continue;
                        const uint32_t a = find(i), c = find(j);
                        if (a != c) parent_[std::max(a, c)] = std::min(a, c);  // lowest index wins: deterministic
                    }
                }
    }
}

void ClumpFinder::analyze(const ParticleFrame& f, Analysis& out) {
    const uint32_t n = uint32_t(f.size());
    const MaterialSet& set = materials();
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
        temps_[i] = particleTempK(material_[i], f.rho[i], f.u[i]);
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

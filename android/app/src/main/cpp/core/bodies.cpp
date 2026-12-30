#include "core/bodies.h"

#include <bit>
#include <numeric>
#include <utility>

#include "core/materials.h"
#include "core/units.h"
#include "shared/gas.h"
#include "shared/hole.h"

namespace theia {
namespace {

constexpr int kRounds = 6;            // of sharing out the matter and looking again where the middles are
constexpr double kLeast = 0.02;       // of what a body weighed at first: with less it is torn apart
constexpr uint32_t kFewest = 24;      // particles, the same
constexpr double kOne = 0.3;          // bodies whose middles are this close, in radii that hold half of the wider one, are one
constexpr double kAlike = 1.1;        // times as heavy, or less: as good as the same
constexpr double kTouching = 0.9;     // of the sum of both radii
constexpr double kStrongTide = 2.5;   // tearing distances: further out a black hole only bends the way of a body
constexpr double kComesBy = 1.2;      // times as far away it has to have been, or else it only circles
constexpr double kMostStays = 0.2;    // of the mass: with less than that left, those that leave are watched too
constexpr double kNearlyAll = 0.98;   // of the matter: the cloud that a collision throws off reaches as far out as this
constexpr double kCloud = 3.0;        // times as far out as what stays: up to there it is part of the picture
constexpr double kCloudGone = 8.0;    // the same: from there on it is forgotten

float squared(const Vec3f& v) { return dot(v, v); }

// Fast bodies are far apart in one moment and through each other in the next. How near they came if both went straight, by the
// ways from one to the other then and now.
double nearest(const Vec3d& before, const Vec3d& now) {
    const Vec3d step = now - before;
    const double square = dot(step, step);
    return length(before + step * (square > 0 ? std::clamp(-dot(before, step) / square, 0.0, 1.0) : 0.0));
}

}  // namespace

int SceneWatch::Well::binOf(float square) {
    constexpr uint32_t kFirst = std::bit_cast<uint32_t>(0x1.0p-16f) >> 21;
    const uint32_t key = std::bit_cast<uint32_t>(std::max(square, 0x1.0p-16f)) >> 21;
    return int(std::min(key - kFirst, uint32_t(kBins - 1)));
}

float SceneWatch::Well::edgeOf(int bin) {
    constexpr uint32_t kFirst = std::bit_cast<uint32_t>(0x1.0p-16f) >> 21;
    return std::bit_cast<float>((kFirst + uint32_t(bin)) << 21);
}

void SceneWatch::Well::dig(const std::array<uint32_t, kBins>& count, double particleMass) {
    const double all = double(std::accumulate(count.begin(), count.end(), 0u));
    const auto radius = [&](int edge) { return scale * std::sqrt(double(edgeOf(edge))); };
    double inside = 0;
    half = most = 0;
    std::array<double, kBins + 1> below{};
    for (int k = 0; k < kBins; ++k) {
        below[size_t(k)] = inside;
        inside += double(count[size_t(k)]);
        for (auto [share, r] : {std::pair{0.5, &half}, std::pair{kMostShare, &most}})
            if (*r == 0 && inside >= share * all && count[size_t(k)])
                *r = std::lerp(radius(k), radius(k + 1), (share * all - below[size_t(k)]) / double(count[size_t(k)]));
    }
    below[kBins] = inside;
    double outside = 0;  // sum of mass over radius of all that is further out
    for (int k = kBins; k >= 0; --k) {
        if (k < kBins) outside += particleMass * double(count[size_t(k)]) / (0.5 * (radius(k) + radius(k + 1)));
        depth[size_t(k)] = float(-(particleMass * below[size_t(k)] / radius(k) + outside));
    }
    inverse = float(1.0 / (scale * scale));
}

float SceneWatch::Well::at(float square) const {
    const float s = square * inverse;
    if (s >= edgeOf(kBins)) return depth[kBins] * std::sqrt(edgeOf(kBins) / s);
    const int k = binOf(s);
    const float from = edgeOf(k), to = edgeOf(k + 1);
    return std::lerp(depth[size_t(k)], depth[size_t(k) + 1], std::max(s - from, 0.0f) / (to - from));
}

void SceneWatch::reset(const Staging& scene, std::span<const uint32_t> material, float particleMass) {
    material_.assign(material.begin(), material.end());
    mass_ = particleMass;
    stars_ = scene.params.stars();
    measuredRock_ = scene.params.measured();
    members_.clear();
    uint32_t bits = 0;
    int hole = 0;
    for (const BodyState& b : scene.bodies) {
        Member m;
        m.id = b.id;
        m.kind = b.type == BodyType::Hole ? ClumpKind::Hole : b.type == BodyType::Star ? ClumpKind::Star : ClumpKind::Planet;
        m.mass = b.mass;
        m.radius = b.radius;
        m.most = b.most;
        if (b.solid()) m.bits = bits++;
        else m.hole = hole++;
        members_.push_back(m);
    }
    pairs_.clear();
    for (const bool holes : {false, true})  // those with a black hole last, see track()
        for (size_t i = 0; i < members_.size(); ++i)
            for (size_t k = 0; k < i; ++k) {
                const Member &a = members_[k], &b = members_[i];
                if (a.hole >= 0 && b.hole >= 0 && a.kind == ClumpKind::Planet && b.kind == ClumpKind::Planet) continue;  // two heavy points
                if ((a.kind == ClumpKind::Hole || b.kind == ClumpKind::Hole) == holes) pairs_.push_back({a.id, b.id});
            }
    ready_.clear();
    have_ = active_ = met_ = false;
    lastTime_ = lastDissipated_ = 0;
    of_.assign(material_.size(), 0);
    for (size_t i = 0; i < material_.size(); ++i)
        for (size_t m = 0; m < members_.size(); ++m)
            if (members_[m].hole < 0 && members_[m].bits == (material_[i] >> 1 & 7u)) of_[i] = uint8_t(m + 1);
}

void SceneWatch::restore(double time, double dissipated, std::span<const uint8_t> membership, const Analysis& then) {
    std::array<uint8_t, 256> own{};
    for (size_t m = 0; m < members_.size(); ++m) {
        const auto c = std::find_if(then.clumps.begin(), then.clumps.end(), [&](const Clump& x) {
            return x.id == members_[m].id && (x.kind == members_[m].kind || (members_[m].kind == ClumpKind::Planet && members_[m].hole >= 0));
        });
        members_[m].gone = c == then.clumps.end();
        members_[m].torn = !members_[m].gone && c->kind != members_[m].kind;
        if (members_[m].gone) {
            met_ = true;
            continue;
        }
        members_[m].at = toFloat(c->pos);
        own[size_t(c - then.clumps.begin()) + 1] = uint8_t(m + 1);
    }
    for (size_t i = 0; i < membership.size(); ++i) of_[i] = own[membership[i]];
    have_ = true;
    lastTime_ = time;
    lastDissipated_ = dissipated;
    track(time, then, {}, true);
    for (const Pair& p : pairs_) met_ |= p.touching;
}

const SceneWatch::Member& SceneWatch::member(uint32_t id) const {
    return *std::find_if(members_.begin(), members_.end(), [id](const Member& m) { return m.id == id; });
}

// Where the densest matter of each body is.
void SceneWatch::findCenters(const ParticleFrame& f) {
    std::array<Vec3d, kMostBodies> pos{};
    std::array<double, kMostBodies> weight{};
    std::array<uint32_t, kMostBodies> count{};
    std::array<uint8_t, kMostBodies + 1> at{};
    for (size_t l = 0; l < live_.size(); ++l) at[live_[l].member + 1] = uint8_t(l + 1);
    for (size_t i = 0; i < f.size(); ++i) {
        const uint8_t l = at[of_[i]];
        if (!l || f.rho[i] <= 0) continue;
        const double w = double(f.rho[i]) * f.rho[i];
        pos[l - 1u] += toDouble(f.pos[i]) * w;
        weight[l - 1u] += w;
        ++count[l - 1u];
    }
    for (size_t l = 0; l < live_.size(); ++l) {
        live_[l].count = count[l];
        if (!count[l]) continue;
        live_[l].pos = members_[live_[l].member].at = toFloat(pos[l] / weight[l]);
    }
    std::erase_if(live_, [&](const Live& l) {
        const Member& m = members_[l.member];
        return l.count < kFewest || l.count * double(mass_) < kLeast * m.mass;
    });
}

// The pull of each body, and how it moves: as the half of its matter that is around its middle. The densest alone can be a
// small star that sinks through a large one, and next to that the large one would seem to fly off.
void SceneWatch::digWells(const ParticleFrame& f) {
    std::array<std::array<uint32_t, Well::kBins>, kMostBodies> count{};
    std::array<std::array<Vec3d, Well::kBins>, kMostBodies> going{};
    std::array<uint8_t, kMostBodies + 1> at{};
    for (size_t l = 0; l < live_.size(); ++l) {
        at[live_[l].member + 1] = uint8_t(l + 1);
        live_[l].well.scale = members_[live_[l].member].radius;
        live_[l].well.inverse = float(1.0 / (live_[l].well.scale * live_[l].well.scale));
    }
    for (size_t i = 0; i < f.size(); ++i)
        if (const uint8_t l = at[of_[i]]; l && f.rho[i] > 0) {
            const size_t bin = size_t(Well::binOf(squared(f.pos[i] - live_[l - 1u].pos) * live_[l - 1u].well.inverse));
            ++count[l - 1u][bin];
            going[l - 1u][bin] += toDouble(f.vel[i]);
        }
    for (size_t l = 0; l < live_.size(); ++l) {
        live_[l].well.dig(count[l], mass_);
        Vec3d sum;
        uint32_t inner = 0;
        for (size_t bin = 0; 2 * inner < live_[l].count; ++bin) {
            sum += going[l][bin];
            inner += count[l][bin];
        }
        live_[l].vel = toFloat(sum / double(inner));
    }
}

// Every particle goes to the body that holds it best, or to none.
void SceneWatch::shareOut(const ParticleFrame& f) {
    for (size_t i = 0; i < f.size(); ++i) {
        of_[i] = 0;
        if (f.rho[i] <= 0) continue;
        float best = 0;
        for (const Live& l : live_)
            if (const float e = 0.5f * squared(f.vel[i] - l.vel) + l.well.at(squared(f.pos[i] - l.pos)); e < best) {
                best = e;
                of_[i] = uint8_t(l.member + 1);
            }
    }
}

bool SceneWatch::alike(size_t a, size_t b) const {
    const auto [less, more] = std::minmax(members_[a].mass, members_[b].mass);
    return more < kAlike * less;
}

// Two bodies that have sunk into each other are one from then on, and the heavier one gives it its name. Of two that began
// with about the same mass it is the first, or a few particles would decide.
void SceneWatch::join() {
    for (size_t a = 0; a < live_.size(); ++a)
        for (size_t b = live_.size(); b-- > a + 1;) {
            const Live &x = live_[a], &y = live_[b];
            const double d = double(length(x.pos - y.pos)), wide = std::max(x.well.half, y.well.half);
            const double fast = double(squared(x.vel - y.vel)), both = double(mass_) * (x.count + y.count);
            if (d > kOne * wide || 0.5 * fast > both / std::max(d, wide)) continue;
            const size_t loses = x.count >= y.count || alike(x.member, y.member) ? b : a, wins = a + b - loses;
            for (uint8_t& o : of_)
                if (o == live_[loses].member + 1) o = uint8_t(live_[wins].member + 1);
            members_[live_[loses].member].gone = true;
            live_.erase(live_.begin() + std::ptrdiff_t(loses));
            if (loses == a) {
                b = live_.size();  // another one stands here now
                if (a >= live_.size()) return;
            }
        }
}

// The same rule where the second of two alike took all matter of the first before their middles were one.
void SceneWatch::renameEaten() {
    for (size_t m = 0; m < members_.size(); ++m) {
        if (members_[m].hole >= 0 || members_[m].gone || std::any_of(live_.begin(), live_.end(), [&](const Live& l) { return l.member == m; })) continue;
        for (Live& l : live_) {
            if (l.member < m || !alike(m, l.member) || double(length(l.pos - members_[m].at)) > l.well.most) continue;
            for (uint8_t& o : of_)
                if (o == l.member + 1) o = uint8_t(m + 1);
            l.member = m;
            break;
        }
    }
}

// A planet beside stars that falls into one is stopped by its gas and comes apart there, see sim_holes.comp. So near to a black
// hole that this tears it apart, what is left of it goes on as a cloud that stays small for long, compared to a star.
void SceneWatch::look(Member& planet, std::span<const gpu::Hole> holes) const {
    planet.gone |= holes[size_t(planet.hole)].met > 1;
    planet.torn |= std::any_of(holes.begin(), holes.end(), [&](const gpu::Hole& h) {
        return h.horizon > 0 && double(length(Vec3f{h.x, h.y, h.z} - planet.at)) < planet.radius * std::cbrt((double(h.mass) + h.swallowed) / planet.mass);
    });
}

void SceneWatch::analyze(const ParticleFrame& f, std::span<const gpu::Hole> holes, Analysis& out) {
    const size_t n = f.size();
    live_.clear();
    for (size_t m = 0; m < members_.size(); ++m)
        if (members_[m].hole < 0 && !members_[m].gone) live_.push_back({m});
    for (int round = 0; round < kRounds; ++round) {
        findCenters(f);
        digWells(f);
        if (round + 1 < kRounds) {
            join();
            shareOut(f);
        }
    }
    renameEaten();
    for (size_t m = 0; m < members_.size(); ++m)
        if (members_[m].hole < 0) members_[m].gone = std::none_of(live_.begin(), live_.end(), [&](const Live& l) { return l.member == m; });

    // As the picture wants them: the first body of the scene, or the heaviest when that is gone, then the others by mass.
    out.clumps.clear();
    double total = double(mass_) * double(n);
    temps_.resize(n);
    const MaterialSet& set = materials();
    for (size_t i = 0; i < n; ++i)
        temps_[i] = f.rho[i] <= 0 ? 0.0f : stars_ ? 1e6f * gasState(f.rho[i], f.u[i]).temperature : particleTempK(set, material_[i], f.rho[i], f.u[i], measuredRock_);
    double swallowed = 0;
    std::vector<size_t> who;  // members in the order of the clumps
    for (size_t m = 0; m < members_.size(); ++m) {
        Member& b = members_[m];
        if (b.hole >= 0) {
            const bool there = size_t(b.hole) < holes.size() && holes[size_t(b.hole)].mass > 0;
            if (there) {
                const gpu::Hole& h = holes[size_t(b.hole)];
                swallowed += double(h.swallowed);
                b.at = {h.x, h.y, h.z};
            }
            if (b.kind == ClumpKind::Hole || !there) b.gone = !there;
            else look(b, holes);
        }
        if (!b.gone) who.push_back(m);
    }
    std::array<Clump, kMostBodies> made{};
    for (const Live& l : live_) made[l.member].radius = members_[l.member].radius * (members_[l.member].most > 0 && l.well.most > 0 ? l.well.most / members_[l.member].most : 1.0);
    for (size_t i = 0; i < n; ++i) {
        if (!of_[i] || members_[of_[i] - 1u].gone) {
            of_[i] = 0;
            continue;
        }
        Clump& c = made[of_[i] - 1u];
        ++c.count;
        c.pos += toDouble(f.pos[i]);
        c.vel += toDouble(f.vel[i]);
        c.ironFraction += double(material_[i] & 1u);
        c.meanTempK += double(temps_[i]);
    }
    for (size_t m : who) {
        Clump& c = made[m];
        const Member& b = members_[m];
        if (b.hole >= 0) {
            const gpu::Hole& h = holes[size_t(b.hole)];
            c.mass = double(h.mass) + h.swallowed;
            c.radius = b.kind == ClumpKind::Hole ? double(h.horizon) : b.radius;
            c.pos = {h.x, h.y, h.z};
            c.vel = {h.vx, h.vy, h.vz};
        } else {
            const double each = 1.0 / std::max(double(c.count), 1.0);
            c.mass = double(mass_) * c.count;
            c.pos = c.pos * each;
            c.vel = c.vel * each;
            c.ironFraction *= each;
            c.meanTempK *= each;
        }
        c.id = b.id;
        c.kind = b.torn ? ClumpKind::Clump : b.kind;
    }
    std::sort(who.begin(), who.end(), [&](size_t a, size_t b) {
        const auto rank = [&](size_t m) { return std::pair{made[m].id == 1 ? 0 : 1, -made[m].mass}; };
        return rank(a) != rank(b) ? rank(a) < rank(b) : made[a].id < made[b].id;
    });
    std::array<uint8_t, kMostBodies + 1> slot{};
    for (size_t m : who) {
        out.clumps.push_back(made[m]);
        slot[m + 1] = uint8_t(out.clumps.size());
    }
    out.membership.resize(n);
    for (size_t i = 0; i < n; ++i) out.membership[i] = slot[of_[i]];
    for (Clump& c : out.clumps) {
        const Clump& main = out.clumps.front();
        if (&c == &main) continue;
        c.distance = length(c.pos - main.pos);
        c.orbit = elementsFromState(c.pos - main.pos, c.vel - main.vel, main.mass + c.mass);
    }

    Outcome& o = out.outcome;
    o = {};
    o.swallowedPercent = 100.0 * swallowed / total;
    const size_t rank = n - 1 - n / 1000;
    std::nth_element(temps_.begin(), temps_.begin() + std::ptrdiff_t(rank), temps_.end());
    o.peakTempK = temps_[rank];
    if (!out.clumps.empty()) {
        const Clump& main = out.clumps.front();
        o.planetMass = main.mass;
        o.planetRadius = main.radius;
        o.escapeSpeed = std::sqrt(2.0 * main.mass / std::max(main.radius, 1e-9));
        // Of the heaviest of the others, as it was built: what is torn already is torn further out.
        const Member* heaviest = nullptr;
        for (const Member& m : members_)
            if (m.hole < 0 && (!heaviest || m.mass > heaviest->mass)) heaviest = &m;
        if (main.kind == ClumpKind::Hole && heaviest) o.rocheLimit = heaviest->radius * std::cbrt(main.mass / heaviest->mass);
    }

    // Loose matter gets away when it is faster than the pull of all bodies together allows.
    std::vector<uint8_t> leaves(n, 0);
    size_t whole = 0, loose = 0, leaving = 0;
    for (size_t i = 0; i < n; ++i) {
        if (f.rho[i] <= 0) continue;
        if (out.membership[i]) {
            ++whole;
            continue;
        }
        double e = 0.5 * double(squared(f.vel[i]));
        for (const Clump& c : out.clumps) {
            const double r = std::max(length(toDouble(f.pos[i]) - c.pos), std::max(c.kind == ClumpKind::Hole ? 1.01 * c.radius : c.radius, 1e-9));
            e += c.mass * (c.kind == ClumpKind::Hole ? double(holeDepth(float(c.radius / r))) : -1.0) / r;
        }
        leaves[i] = e > 0;
        ++(e > 0 ? leaving : loose);
    }
    o.wholePercent = 100.0 * double(whole) / double(n);
    o.escapingPercent = 100.0 * double(leaving) / double(n);
    o.diskMassLunar = double(mass_) * double(loose) / units::kLunarMass;

    // Where there is something to look at.
    const bool all = double(whole + loose) < kMostStays * double(n);
    size_t seen = 0;
    for (size_t i = 0; i < n; ++i)
        if (f.rho[i] > 0 && (all || !leaves[i])) o.middle += toDouble(f.pos[i]), o.drift += toDouble(f.vel[i]), ++seen;
    o.middle = o.middle / std::max(double(seen), 1.0);
    o.drift = o.drift / std::max(double(seen), 1.0);
    if (seen == 0 && !out.clumps.empty()) o.middle = out.clumps.front().pos, o.drift = out.clumps.front().vel;  // a black hole has it all
    const Vec3f middle = toFloat(o.middle);
    const auto reach = [&](double share, bool everything) {
        far_.clear();
        for (size_t i = 0; i < n; ++i)
            if (f.rho[i] > 0 && (everything || !leaves[i])) far_.push_back(length(f.pos[i] - middle));
        if (far_.empty()) return 0.0;
        const size_t outer = size_t(double(far_.size() - 1) * share);
        std::nth_element(far_.begin(), far_.begin() + std::ptrdiff_t(outer), far_.end());
        return double(far_[outer]);
    };
    o.extent = reach(kMostShare, all);
    if (!all && leaving && o.extent > 0) {
        // Little by little: the first particle that gets away is no cloud yet.
        const double cloud = reach(kNearlyAll, true) / o.extent, thick = std::min(double(leaving) / ((1 - kNearlyAll) * double(n)), 1.0);
        o.extent *= std::lerp(1.0, std::clamp(cloud, 1.0, kCloud), thick * (1 - smoothstep(kCloud, kCloudGone, cloud)));
    }
    if (out.clumps.empty()) {  // nothing is left in one piece
        Clump debris;
        debris.id = 1;
        debris.count = uint32_t(seen);
        debris.mass = double(mass_) * double(seen);
        debris.pos = o.middle;
        debris.vel = o.drift;
        out.clumps.push_back(debris);
    }
}

// `quietly`: only takes note.
void SceneWatch::track(double time, const Analysis& a, const Vec3f& shockCenter, bool quietly) {
    const auto find = [&](uint32_t id) -> const Clump* {
        const auto c = std::find_if(a.clumps.begin(), a.clumps.end(), [id](const Clump& x) { return x.id == id && x.kind != ClumpKind::Clump; });
        return c == a.clumps.end() ? nullptr : &*c;
    };
    const auto collide = [&](double mass) {
        if (active_ || quietly) return;
        active_ = true;
        pending_ = {met_ ? ImpactEvent::Type::Recollision : ImpactEvent::Type::PeakImpact, time, 0, mass / units::kLunarMass, shockCenter};
    };
    uint32_t crashed = 0;  // bits: ids. What has just crashed into something else is not torn by a black hole as well
    for (Pair& p : pairs_) {
        if (p.lost) continue;
        const Clump *x = find(p.a), *y = find(p.b);
        const Member &mx = member(p.a), &my = member(p.b);
        if (mx.kind == ClumpKind::Hole && my.kind == ClumpKind::Hole) {
            p.lost = !x || !y;
            const Member& gone = x ? my : mx;
            if (!p.lost || quietly || !have_ || crashed >> gone.id & 1u) continue;
            crashed |= 1u << gone.id;  // which of the others has it does not matter
            ready_.push_back({met_ ? ImpactEvent::Type::Recollision : ImpactEvent::Type::PeakImpact, time, 0, gone.mass / units::kLunarMass, gone.at});
            met_ = true;
            continue;
        }
        const Member* hole = mx.kind == ClumpKind::Hole ? &mx : my.kind == ClumpKind::Hole ? &my : nullptr;
        const Member& other = hole == &mx ? my : mx;
        const double tide = hole ? kStrongTide * other.radius * std::cbrt(hole->mass / other.mass) : 0.0;
        const double lighter = hole ? other.mass : std::min(mx.mass, my.mass);
        const Member* planet = hole ? nullptr : mx.hole >= 0 ? &mx : my.hole >= 0 ? &my : nullptr;  // beside a star, which does not feel it
        const auto fallIn = [&] {  // into one star, however near another one is
            const bool told = std::any_of(pairs_.begin(), pairs_.end(), [&](const Pair& q) { return q.touching && (q.a == planet->id || q.b == planet->id); });
            if (!quietly && !told) ready_.push_back({ImpactEvent::Type::Recollision, time, 0, lighter / units::kLunarMass, planet->at});
            p.touching = true;
        };
        const auto comeBy = [&](double when) { ready_.push_back({ImpactEvent::Type::Flyby, when, 0, lighter / units::kLunarMass, p.at}); };
        const double before = length(p.way), was = dot(p.way, p.speed);  // below 0: they came closer
        if (!x || !y) {  // one of them is gone: into the other, or torn before it was closest. Or both, blown to bits
            p.lost = true;
            if (quietly || !have_) continue;
            const bool near = nearest(p.way, p.way + p.speed * (time - lastTime_)) < 1.6 * (mx.radius + my.radius);
            if (planet && near && !planet->torn) fallIn();
            if (!hole && !planet && near && !p.touching) collide(lighter);
            if (!hole && near) crashed |= 1u << p.a | 1u << p.b;
            if (!hole || crashed >> other.id & 1u || was >= 0 || before >= tide || p.farthest <= kComesBy * before) continue;
            crashed |= 1u << other.id;  // seen from the other holes it is gone as well
            comeBy(time);
            continue;
        }
        const Vec3d way = y->pos - x->pos, speed = y->vel - x->vel;
        const double apart = length(way), closing = dot(way, speed);
        p.at = toFloat((hole == &mx ? y : x)->pos);
        p.farthest = std::max(p.farthest, apart);
        if (hole) {
            if (have_ && was < 0 && closing >= 0) {
                const double closest = std::min(apart, before);
                if (!quietly && closest < tide && p.farthest > kComesBy * closest) comeBy(std::lerp(lastTime_, time, was / (was - closing)));
                p.farthest = apart;
            }
        } else {
            const double touch = x->radius + y->radius;
            const bool touches = (have_ && !quietly ? nearest(p.way, way) : apart) < kTouching * touch;
            if (touches && planet) fallIn();
            else if (touches && !p.touching) collide(lighter);
            p.touching = touches || (p.touching && apart < 1.2 * touch);
        }
        p.way = way;
        p.speed = speed;
    }
}

bool SceneWatch::feed(double time, double dissipated, const Vec3f& center, const Analysis& a, ImpactEvent& event) {
    const double power = have_ && time > lastTime_ ? (dissipated - lastDissipated_) / (time - lastTime_) : 0.0;
    track(time, a, center, !have_);
    have_ = true;
    lastTime_ = time;
    lastDissipated_ = dissipated;
    if (active_) {
        if (power >= pending_.power) {
            pending_.power = power;
            pending_.time = time;
            pending_.position = center;
        } else if (power <= 0.75 * pending_.power) {
            active_ = false;
            met_ = true;
            ready_.push_back(pending_);
        }
    }
    if (ready_.empty()) return false;
    event = ready_.front();
    ready_.pop_front();
    return true;
}

}  // namespace theia

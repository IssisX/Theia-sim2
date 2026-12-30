// Scenes of galaxies: where each of them starts, and how they are going to fly by each other.
#include "core/scenario.h"
#include "shared/galaxy.h"
#include "shared/render_types.h"

namespace theia {
namespace {

// So near each other they are inside each other's dark matter, and what of it lies farther out does not pull them together. This
// share of their mass does, after whole runs of the solver: they pass each other when and where it tells, within a few percent.
constexpr double kFelt = 0.55, kDeep = 0.3;
constexpr double kForeseen = 80.0, kStep = 0.02;

Forecast flight(std::vector<Mover> all) {
    const auto pull = [&] {
        std::vector<Vec3d> out(all.size());
        for (size_t i = 0; i < all.size(); ++i)
            for (size_t j = 0; j < i; ++j) {
                const Vec3d way = all[j].pos - all[i].pos;
                const double d2 = dot(way, way) + kDeep * kDeep, by = kFelt / (d2 * std::sqrt(d2));
                out[i] += way * (all[j].mass * by);
                out[j] -= way * (all[i].mass * by);
            }
        return out;
    };
    Forecast f;
    f.paths.resize(all.size());
    f.times.resize(all.size());
    std::vector<Vec3d> now = pull();
    std::vector<double> apart(all.size() * all.size(), 0.0);
    double t = 0, end = kForeseen;
    for (int step = 0; t < end; ++step) {
        if (step % 10 == 0)
            for (size_t i = 0; i < all.size(); ++i) f.paths[i].push_back(toFloat(all[i].pos)), f.times[i].push_back(float(t));
        for (size_t i = 0; i < all.size(); ++i) all[i].vel += now[i] * (0.5 * kStep), all[i].pos += all[i].vel * kStep;
        now = pull();
        for (size_t i = 0; i < all.size(); ++i) all[i].vel += now[i] * (0.5 * kStep);
        t += kStep;
        for (size_t i = 0; f.first.a < 0 && i < all.size(); ++i)
            for (size_t j = 0; j < i; ++j) {
                double& last = apart[i * all.size() + j];
                const double d = length(all[i].pos - all[j].pos);
                if (step > 0 && d > last && step * kStep > 1 && dot(all[i].pos - all[j].pos, all[i].vel - all[j].vel) > 0 && last > 0) {
                    f.first = {int(j), int(i), false, t, last, length(all[i].vel - all[j].vel), (all[i].pos + all[j].pos) * 0.5};
                    end = std::min(1.5 * t, kForeseen);
                    break;
                }
                last = d;
            }
    }
    f.duration = t;
    f.around.assign(all.size(), t);
    return f;
}

}  // namespace

std::vector<GalaxyPlace> galaxiesOf(const Staging& s) {
    std::vector<GalaxyPlace> out;
    for (size_t i = 0; i < s.bodies.size(); ++i) {
        const uint32_t lies = s.params.bodies[i].told;
        out.push_back({s.bodies[i].pos, s.bodies[i].vel, leanOf(lies), towardOf(lies)});
    }
    return out;
}

const Staging& ScenarioBuilder::stageGalaxies(const ImpactParams& p) {
    const units::Unit unit = p.unit();
    std::vector<GalaxyModel> models;
    std::vector<float> weights;
    for (const PlacedBody& b : p.bodies) models.push_back(galaxyOf(massOf(b, unit))), weights.push_back(b.mass);
    const bool same = staging_.params.galaxies() && weights == builtWeights_ && p.seed == builtSeed_ && p.particleCount == builtCount_;
    if (!same) {
        GalaxyParticles made = makeGalaxies(models, p.particleCount, p.seed);
        stars_ = std::move(made.all);
        split_ = made.split;
        sun_ = sunAmong(stars_, models[0]);
        builtWeights_ = weights;
        builtSeed_ = p.seed;
        builtCount_ = p.particleCount;
        parts_.clear();
        builtRatio_ = -1;  // whatever is not a galaxy has to start anew after this
        ++placement_;
    }
    Staging& s = staging_;
    s = {};
    s.params = p;
    s.split = split_;

    const size_t n = models.size();
    size_t main = 0;
    uint32_t others = 0;
    for (size_t i = 1; i < n; ++i)
        if (models[i].mass() > models[main].mass()) main = i;
    Vec3d center, drift;
    for (size_t i = 0; i < n; ++i) {
        BodyState b;
        b.type = BodyType::Galaxy;
        b.mass = models[i].mass();
        b.radius = 2.5 * models[i].disc.length;
        b.most = 4 * models[i].disc.length;
        b.id = i == main ? 1 : i < main ? uint32_t(i) + 2 : uint32_t(i) + 1;
        // Ours and its neighbor have a name.
        const auto first = [&](float mass) { return std::find(weights.begin(), weights.end(), mass) - weights.begin() == ptrdiff_t(i); };
        b.ordinal = first(kMilkyWaySuns) ? kIsMilkyWay : first(kAndromedaSuns) ? kIsAndromeda : kIsMilkomeda + ++others;
        b.particles = uint32_t(std::count_if(stars_.begin(), stars_.end(), [&](const ParticleInit& q) { return q.material >> GALAXY_WHICH == i; }));
        b.pos = toDouble(p.bodies[i].pos);
        b.vel = toDouble(p.bodies[i].vel);
        s.mass += b.mass;
        center += b.pos * b.mass;
        drift += b.vel * b.mass;
        s.bodies.push_back(b);
    }
    std::vector<Mover> movers;
    Vec3d spin;
    for (BodyState& b : s.bodies) {
        b.pos -= center / s.mass;
        b.vel -= drift / s.mass;
        spin += cross(b.pos, b.vel) * b.mass;
        movers.push_back({b.pos, b.vel, b.mass, b.radius});
    }
    s.angularMomentum = length(spin);
    const GalaxyPlace home = galaxiesOf(s)[0];
    s.sun = {sun_, home.pos + home.turned(toDouble(stars_[sun_].pos)), home.vel + home.turned(toDouble(stars_[sun_].vel))};
    s.target = s.bodies[0];
    s.impactor = s.bodies[n > 1 ? 1 : 0];
    s.contactDistance = s.target.radius + s.impactor.radius;
    s.escapeSpeed = std::sqrt(2 * s.mass / s.contactDistance);
    s.forecast = flight(movers);
    const Meeting& m = s.forecast.first;
    s.approach.contactTime = m.time;
    s.approach.contactPos = m.at;
    s.approach.impactSpeed = m.speed;
    s.approach.closestApproach = m.distance;
    return s;
}

// How far from the middle of its galaxy each particle was at first, in lengths of the disc, up to 8, in 16 bits.
std::vector<uint32_t> galaxyHomes(const std::vector<ParticleInit>& around, const Staging& s) {
    std::vector<double> disc;
    for (const PlacedBody& b : s.params.bodies) disc.push_back(galaxyOf(massOf(b, s.params.unit())).disc.length);
    std::vector<uint32_t> out;
    out.reserve(2 * around.size());
    for (const ParticleInit& q : around) {
        const double far = double(length(q.pos)) / disc[q.material >> GALAXY_WHICH];
        out.push_back(uint32_t(std::lround(std::min(far / GALAXY_HOMES, 1.0) * 65535)));
        out.push_back(0);
    }
    return out;
}

}  // namespace theia

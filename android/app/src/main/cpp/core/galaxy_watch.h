// What becomes of galaxies: where the nucleus of each of them is, when two of them pass each other and when they have become one,
// and how many of their stars and how much of their gas stays with them. For galaxies this stands where SceneWatch stands for other
// scenes, and it speaks in the same terms, see core/analysis.h.
#pragma once
#include <deque>
#include <span>
#include <vector>

#include "core/analysis.h"
#include "core/scenario.h"

namespace theia {

class GalaxyWatch {
public:
    // `material`: of all particles, see shared/galaxy.h.
    void reset(const Staging& scene, std::span<const uint32_t> material);
    // Continues from an earlier moment: what was one then stays one.
    void restore(double time, std::span<const uint8_t> membership, const Analysis& then);

    // `out.membership` tells which galaxy a particle came with. Once two are one, all of both is in that one.
    void analyze(double time, const ParticleFrame& f, Analysis& out);
    // Feed moments in time order. Returns true and fills `event` when two have passed each other, or have become one.
    bool feed(double time, const Analysis& a, ImpactEvent& event);

private:
    struct One {  // as the scene began with it
        uint32_t id = 0;
        double mass = 0, radius = 0;
        double disc = 0, dark = 0;   // the lengths of its parts, see core/galaxy.h
        std::vector<uint32_t> core;  // particles of its bulge
        Vec3d pos, vel;              // of its nucleus, when it was seen last
        size_t in = 0;               // whose name it goes by: its own, or that of the one it is part of
    };
    void findNucleus(One& g, const ParticleFrame& f);
    void join(double time);

    std::vector<One> all_;
    std::vector<uint32_t> material_;
    std::array<double, 3> each_{};  // mass of a particle of gas, of stars, of dark matter
    std::vector<std::pair<float, float>> far_;

    // Two of them.
    struct Pair {
        size_t a, b;
        double together = -1;  // since when their nuclei are in one place
        Vec3d way{}, speed{};  // from one to the other, when they were seen last
        double farthest = 0;   // since they were closest
        bool seen = false, done = false;
    };
    std::vector<Pair> pairs_;
    double lastTime_ = 0;
    std::deque<ImpactEvent> ready_;
};

}  // namespace theia

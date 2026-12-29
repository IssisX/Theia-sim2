// What becomes of the bodies of a scene: which matter still belongs to which star or planet, what is left loose around them
// or a black hole, what is gone, and when two bodies met. For scenes this stands where the clump finder stands for the crash
// of two planets, and it speaks in the same terms, see core/analysis.h.
#pragma once
#include <array>
#include <deque>
#include <span>
#include <vector>

#include "core/analysis.h"
#include "core/scenario.h"
#include "shared/gpu_types.h"

namespace theia {

class SceneWatch {
public:
    void reset(const Staging& scene, std::span<const uint32_t> material, float particleMass);
    // Continues from an earlier moment: what was gone then stays gone.
    void restore(double time, double dissipated, std::span<const uint8_t> membership, const Analysis& then);

    // `holes`: at that moment. A particle without density has been swallowed by one.
    void analyze(const ParticleFrame& f, std::span<const gpu::Hole> holes, Analysis& out);
    // Feed moments in time order. Returns true and fills `event` when two bodies have met: at the peak of the heat they made,
    // or where one of them was closest to a black hole that tears it.
    bool feed(double time, double dissipated, const Vec3f& shockCenter, const Analysis& a, ImpactEvent& event);

private:
    // A body as the scene began with it.
    struct Member {
        uint32_t id = 0;
        ClumpKind kind = ClumpKind::Star;
        double mass = 0, radius = 0, most = 0;
        int hole = -1;      // which of the heavy points: black holes, and planets beside stars
        uint32_t bits = 0;  // which of the particles, in their materials
        Vec3f at{};         // where its middle was last
        bool gone = false, torn = false;
    };
    // How deep the matter of a body sits in its own pull, as if that were round. Kept by squares of the radius, in steps
    // that the bits of a float give for nothing: four to every doubling.
    struct Well {
        static constexpr int kBins = 128;
        std::array<float, kBins + 1> depth{};
        double scale = 1, half = 0, most = 0;  // the radii that hold half and most of it
        float inverse = 1;                     // of the squared scale
        static int binOf(float square);
        static float edgeOf(int bin);
        void dig(const std::array<uint32_t, kBins>& count, double particleMass);
        float at(float square) const;
    };
    struct Live {
        size_t member = 0;
        Vec3f was;  // where the middle of its matter lay when it was looked at before
        Vec3f pos, vel;
        uint32_t count = 0;
        Well well;
    };
    void findCenters(const ParticleFrame& f);
    void digWells(const ParticleFrame& f);
    void shareOut(const ParticleFrame& f);
    void join();
    void renameEaten();
    bool alike(size_t a, size_t b) const;  // members that began with about the same mass
    const Member& member(uint32_t id) const;
    void look(Member& planet, const Vec3f& was, std::span<const gpu::Hole> holes) const;

    std::vector<Member> members_;
    std::vector<uint32_t> material_;
    std::vector<Live> live_;
    std::vector<uint8_t> of_;  // which member each particle belongs to, + 1
    std::vector<float> temps_, far_;
    bool measuredRock_ = false, stars_ = false;
    float mass_ = 0;

    // Two bodies on their way past each other.
    struct Pair {
        uint32_t a, b;         // ids
        Vec3d way{}, speed{};  // from one to the other, when both were seen last
        double farthest = 0;   // since they were closest
        bool touching = false, lost = false;
        Vec3f at{};            // beside a black hole: where the other one was last
    };
    void track(double time, const Analysis& a, const Vec3f& shockCenter, bool quietly);
    std::vector<Pair> pairs_;
    std::deque<ImpactEvent> ready_;
    bool have_ = false, active_ = false, met_ = false;
    double lastTime_ = 0, lastDissipated_ = 0;
    ImpactEvent pending_;
};

}  // namespace theia

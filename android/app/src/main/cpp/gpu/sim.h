// The GPU solver: Hilbert-sorted particles, implicit 8-ary tree, Barnes-Hut gravity and grad-h SPH
// over neighbor lists, integrated with kick-drift-kick leapfrog and a global adaptive step.
//
// Steps come in cycles. Pressure acts on the scale of one particle and needs every step; gravity
// changes slowly, so it is evaluated once per cycle and applied as kicks at the cycle's two ends
// (r-RESPA). The tree and the neighbor lists are rebuilt at the same moment.
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "core/planet.h"
#include "gpu/device.h"
#include "gpu/radix_sort.h"
#include "shared/gpu_types.h"

namespace theia {

// How a body turns about an axis along z, in radians per code time.
struct BodySpin {
    Vec3f center{};
    float rate = 0;
};

// The particles of galaxies are of three sorts, one behind the other: gas, stars, dark matter, see shared/galaxy.h. Those of a
// sort weigh the same.
struct GalaxySorts {
    uint32_t gas = 0, starsEnd = 0;  // where the first two end, whole groups of 64. 0: there are no galaxies
    std::array<double, 3> mass{};    // of one particle of each
    double softness = 0, darkSoftness = 0;  // gravity is softened over that, for dark matter more
    double massOf(uint32_t id) const { return mass[id < gas ? 0 : id < starsEnd ? 1 : 2]; }
    double totalMass(uint32_t particles) const { return mass[0] * gas + mass[1] * (starsEnd - gas) + mass[2] * (particles - starsEnd); }
};

struct SimSettings {
    uint32_t particles = 32768;
    double totalMass = 1.02;
    double coolingBoost = 500;
    double snapshotInterval = 0.1;  // code time
    float theta = 0.55f;
    float cfl = 0.5f;
    bool shockEngine = false;  // sharper shocks, see sim_hydro.glsl
    bool small = false;         // small worlds: in their own units, and solid rock holds its shape. No shock engine there
    bool measuredRock = false;  // rock and iron by shared/rock.h instead of eos.h
    bool stars = false;         // gas by shared/gas.h instead of either, in the units of stars. No shock engine there
    std::vector<gpu::Hole> holes;  // black holes, and planets beside stars, MAX_POINTS at most. They act from launch on
    GalaxySorts galaxies;       // instead of all that, in the units of galaxies
    BodySpin target, impactor;  // from launch on. Settling gives the bodies the shape for it
};

struct SimPush {
    uint32_t first = 0, count = 0, a = 0, b = 0;
    Vec4f v0{}, v1{}, v2{}, v3{};
};

// Where two bodies are that fly through empty space, and how fast.
struct FlightPoint {
    double time = 0;
    std::array<Vec3f, 2> pos, vel;
    float fastest = 0;  // of all their matter, with the turning
};

// Full particle state in particle-id order, used for restore and branch.
struct ParticleState {
    std::vector<Vec4f> posMass;
    std::vector<Vec4f> velU;
    std::vector<float> rho;
    std::vector<uint32_t> material;  // and the last shock in the upper half, see front.glsl
    std::vector<uint32_t> stress;    // of small worlds, STRESS_WORDS each, see core/snapshot.h
};

class GpuSim {
public:
    // Search is the density of particles that have no lists yet, which costs many times as much. Fit goes over the queue of
    // those whose list ran over.
    enum class Pass : uint8_t { Sort, Drift, Tree, Search, Density, Hydro, Reach, Groups, Leaves, Lists, Fit, Gravity, Kick, Clock, Finish, Flight, Count };
    static constexpr int kPassCount = int(Pass::Count);
    static constexpr uint32_t kCycle = 4;  // steps per gravity evaluation
    static const char* passName(Pass p);
    // Average cost of a step per particle, given each pass's cost per particle.
    static double stepCost(const std::array<double, kPassCount>& pass);

    GpuSim(vk::Device& device, const RadixSortPipelines& sort);
    ~GpuSim();

    // Takes effect with the next upload or restore. The device must be idle unless the memory is made for these settings,
    // because then all of it is made anew.
    void configure(const SimSettings& settings);
    bool madeFor(uint32_t particles, bool small) const { return particles == cfg_.n && small == settings_.small; }
    void useShockEngine(bool on) { settings_.shockEngine = on; }  // from the next cycle on
    const SimSettings& settings() const { return settings_; }
    uint32_t particles() const { return cfg_.n; }
    const gpu::SimConfig& config() const { return cfg_; }

    // Fills a caller-owned upload buffer of stagingBytes() and records the copy to the GPU. The picture has the
    // particles at once, before the solver's first cycle.
    VkDeviceSize stagingBytes() const { return VkDeviceSize(cfg_.n) * (settings_.small ? 136 : 104); }
    void recordUpload(VkCommandBuffer cmd, const vk::Buffer& staging, const std::vector<ParticleInit>& particles);
    // Resumes from a recorded moment; `at` supplies the clock and the energy ledger.
    void recordRestore(VkCommandBuffer cmd, const vk::Buffer& staging, const ParticleState& state,
                       const gpu::SimState& at, double nextSnapshot);

    // Damped settling at t = 0; ends when recordLaunch() installs the bulk velocities, one for each body. Galaxies know neither:
    // their particles come with speeds of their own, and the run begins with the first cycle.
    void recordSettleMode(VkCommandBuffer cmd);
    // Bodies that will meet at `contactSpeed` around `contactTime` take short enough steps until then
    // that they do not sink into each other before the first forces between them act.
    void recordLaunch(VkCommandBuffer cmd, std::span<const Vec3f> velocities, double contactTime = 0, double contactSpeed = 0);
    void recordLaunch(VkCommandBuffer cmd, const Vec3f& target, const Vec3f& impactor, double contactTime = 0, double contactSpeed = 0) {
        recordLaunch(cmd, std::array{target, impactor}, contactTime, contactSpeed);
    }
    // Only small worlds, right after a launch or restore: as long as nothing happens to the two, each cycle takes them as they
    // are to the next of these points, turning, which costs next to nothing. The first point is where they are now. From the
    // last one on everything is calculated. Energies stay as they were found before.
    void fly(std::vector<FlightPoint> legs);
    bool flying() const { return cycles_ > 0 && cycles_ < legs_.size(); }  // in the cycle at hand
    // The same as they are now set up, before launch.
    void recordHoles(VkCommandBuffer cmd, const std::vector<gpu::Hole>& holes);
    // Shifts the bodies without touching their internal state, for dragging before launch. Drops what is left of a cycle,
    // whose passes would not agree on the positions: then an upload has to follow before the solver goes on.
    void recordTranslate(VkCommandBuffer cmd, std::span<const Vec3f> shifts);
    void recordTranslate(VkCommandBuffer cmd, const Vec3f& target, const Vec3f& impactor) { recordTranslate(cmd, std::array{target, impactor}); }
    // Snapshots come by themselves, one per interval. This one holds the end of a finished cycle whether it is
    // due or not; all `taken` before it must have been consumed.
    void recordSnapshot(VkCommandBuffer cmd, uint32_t taken);
    // How long steps may be while two bodies of so dense a matter meet, from `at` until it is `over`.
    gpu::Touch touchOf(double at, double over, double speed, double density) const;
    // All that are about to meet or do so right now, the first ones first. Those told before do not count any more.
    void recordTouches(VkCommandBuffer cmd, std::span<const gpu::Touch> touches);
    void recordSnapshotAck(VkCommandBuffer cmd, uint32_t consumed);
    void recordSnapshotInterval(VkCommandBuffer cmd, double interval);

    // The solver advances in cycles of kCycle steps. Positions, velocities, gravity, diagnostics and
    // the picture belong to one moment at the end of a cycle. A cycle can span several display frames:
    // `admit` is told what is left of a pass and answers how many particles still fit. The heavy
    // passes are cut there, to a multiple of kGrain; the others run whole or wait. The next call
    // resumes where this one ended.
    struct Slice {
        Pass pass;
        uint32_t first, count;
        bool flag;  // drift: opens a cycle, density, hydro and kick: close one, groups and leaves: follow a sort
    };
    static constexpr uint32_t kGrain = 4096;
    static bool divisible(Pass p);
    // The least that is worth a portion of its own, a multiple of kGrain, 0 for passes that run whole. A GPU needs some
    // thousand walkers to have all of its cores busy: fewer take it as long as those and get next to nothing done.
    static uint32_t portion(Pass p);
    using Admit = std::function<uint32_t(const Slice&)>;
    using Mark = std::function<void(const Slice&)>;
    // Records up to one cycle. Returns true when it is complete and waits for the hand-over, which
    // gives it to the picture and lets the next one begin.
    bool recordCycle(VkCommandBuffer cmd, const Admit& admit = nullptr, const Mark& mark = nullptr);
    void recordHandover(VkCommandBuffer cmd);
    void recordFullCycle(VkCommandBuffer cmd);  // both
    bool cycleInProgress() const { return cursor_ != 0 || offset_ != 0; }
    bool cycleReady() const { return cursor_ == plan_.size(); }
    // Fraction of the cycle in progress that is done, given each pass's cost per particle.
    double progress(const std::array<double, kPassCount>& cost) const;

    const vk::Buffer& stateBuffer() const { return state_; }
    const vk::Buffer& snapshotData() const { return snapData_; }
    const vk::Buffer& snapshotStress() const { return snapStress_; }  // only of small worlds
    const vk::Buffer& snapshotHeaders() const { return snapHeaders_; }

    // Buffers the renderer reads.
    struct View {
        const vk::Buffer *config, *path, *cold;
    };
    View view() const;
    // Solver state in its own order, for tests.
    struct Arrays {
        const vk::Buffer *pos, *vel, *acc, *grav, *pred, *thermo, *aux, *surf, *meta, *list, *listHead, *group, *leafLists, *stress;
    };
    Arrays arrays() const {
        return {&pos_, &vel_, &acc_, &grav_, &pred_, &thermo_, &aux_, &surf_, &meta_, &list_, &listHead_, &group_, &leafLists_, &stress_};
    }

private:
    void release();
    void planCycle();
    uint32_t sizeOf(Pass p) const;                     // so many particles it goes over
    void recordPath(VkCommandBuffer cmd, bool still);  // where the particles are, for the picture
    void recordSlice(VkCommandBuffer cmd, const Slice& s);
    void recordDueSnapshot(VkCommandBuffer cmd);
    // The first `bytes` of a buffer.
    void copyOver(VkCommandBuffer cmd, const vk::Buffer* from, const vk::Buffer& to, VkDeviceSize bytes);
    void makeStress();
    void dispatch(VkCommandBuffer cmd, VkPipeline pipeline, uint32_t invocations, const SimPush& push = {});
    uint32_t withWalkers(uint32_t count) const;
    void recordHolePass(VkCommandBuffer cmd, bool drift);
    void moveBodies(VkCommandBuffer cmd, std::span<const Vec3f> ways, bool shift);
    void updateState(VkCommandBuffer cmd, size_t offset, const void* data, size_t size);
    gpu::SimState beginning() const;
    void resetState(VkCommandBuffer cmd, const gpu::SimState& from, double nextSnapshot, float velocityKeep);
    // seen: density and surface are known. stressed: so is the stress in small worlds
    void copyParticles(VkCommandBuffer cmd, const vk::Buffer& staging, bool seen, bool stressed = false);

    vk::Device& device_;
    const RadixSortPipelines& sortPipelines_;
    SimSettings settings_{};
    gpu::SimConfig cfg_{};
    std::unique_ptr<RadixSort> sort_;

    VkDescriptorSetLayout setLayout_, auxLayout_;
    VkPipelineLayout layout_;
    VkPipeline kickdrift_, kickdriftHoles_, axes_, keys_, gather_, gatherMeta_, gatherStrain_, leaf_, upward_, hmax_, groups_, leaves_, lists_, fit_, density_, densityRock_, densityGas_, gravity_, hydro_,
        hydroShock_, hydroStrength_, gatherStress_, kick_, kickRock_, kickGas_, holes_, diag_, diagRock_, diagGas_, advance_, front_, snapshot_, snapshotStress_, launch_, flight_, path_;
    // Of galaxies, instead of the ones above.
    struct { VkPipeline keys, groups, leaves, density, gravity, kick, diag, shine; } galaxy_;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE, keySet_ = VK_NULL_HANDLE, metaSet_ = VK_NULL_HANDLE,
                    pathSet_ = VK_NULL_HANDLE, frontSet_ = VK_NULL_HANDLE, strainSet_ = VK_NULL_HANDLE, fellSet_ = VK_NULL_HANDLE, stressSet_ = VK_NULL_HANDLE,
                    snapSet_ = VK_NULL_HANDLE, snapStressSet_ = VK_NULL_HANDLE;

    vk::Buffer config_, state_, pos_, vel_, acc_, pred_, thermo_, aux_, grav_, surf_, meta_, metaTmp_, ledger_,
        ledgerTmp_, paths_, fronts_, nodes_, boxes_, cold_, scratch_, list_, listHead_, group_, leafLists_, mates_, strain_, strainOf_, fell_, stress_, stressOf_, snapData_, snapStress_, snapHeaders_;

    std::vector<Slice> plan_;  // the passes of the next cycle
    size_t cursor_ = 0;        // the pass at hand
    uint32_t offset_ = 0;      // particles of it that are done
    uint64_t cycles_ = 0;      // since the last upload or launch
    std::vector<FlightPoint> legs_;
    std::array<gpu::Touch, MAX_TOUCHES> told_{};  // what the solver knows of those that meet
    bool shockEngine_ = false; // calculates the cycle at hand
    bool strainKnown_ = false; // from the step before
    bool stressKnown_ = false; // the stress in it, likewise
    bool stressTaken_ = false; // from a recording, and neighbors have yet to see it
};

}  // namespace theia

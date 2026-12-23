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
#include <vector>

#include "core/planet.h"
#include "gpu/device.h"
#include "gpu/radix_sort.h"
#include "shared/gpu_types.h"

namespace theia {

struct SimSettings {
    uint32_t particles = 32768;
    double totalMass = 1.02;
    double coolingBoost = 500;
    double snapshotInterval = 0.1;  // code time
    float theta = 0.55f;
    float cfl = 0.25f;
};

struct SimPush {
    uint32_t first = 0, count = 0, a = 0, b = 0;
    Vec4f v0{}, v1{};
};

// Full particle state in particle-id order, used for restore and branch.
struct ParticleState {
    std::vector<Vec4f> posMass;
    std::vector<Vec4f> velU;
    std::vector<float> rho;
    std::vector<uint32_t> material;
};

class GpuSim {
public:
    enum class Pass : uint8_t { Sort, Drift, Tree, Density, Hydro, Reach, Groups, Lists, Gravity, Kick, Clock, Finish, Count };
    static constexpr int kPassCount = int(Pass::Count);
    static const char* passName(Pass p);
    // Average cost of a step per particle, given each pass's cost per particle.
    static double stepCost(const std::array<double, kPassCount>& pass);

    GpuSim(vk::Device& device, const RadixSortPipelines& sort);
    ~GpuSim();

    // Takes effect with the next upload or restore. The device must be idle when the particle
    // count changes, because that reallocates everything.
    void configure(const SimSettings& settings);
    const SimSettings& settings() const { return settings_; }
    uint32_t particles() const { return cfg_.n; }
    const gpu::SimConfig& config() const { return cfg_; }

    // Fills a caller-owned upload buffer of stagingBytes() and records the copy to the GPU.
    VkDeviceSize stagingBytes() const { return VkDeviceSize(cfg_.n) * 72; }
    void recordUpload(VkCommandBuffer cmd, const vk::Buffer& staging, const std::vector<ParticleInit>& particles);
    // Resumes from a recorded moment; `at` supplies the clock and the energy ledger.
    void recordRestore(VkCommandBuffer cmd, const vk::Buffer& staging, const ParticleState& state,
                       const gpu::SimState& at, double nextSnapshot);

    // Damped settling at t = 0; ends when recordLaunch() installs the bulk velocities.
    void recordSettleMode(VkCommandBuffer cmd);
    void recordLaunch(VkCommandBuffer cmd, const Vec3f& target, const Vec3f& impactor);
    // Shifts the bodies without touching their internal state, for dragging before launch.
    void recordTranslate(VkCommandBuffer cmd, const Vec3f& target, const Vec3f& impactor);
    void recordSnapshotAck(VkCommandBuffer cmd, uint32_t consumed);
    void recordSnapshotInterval(VkCommandBuffer cmd, double interval);

    // Work is divided into slices so a step can span several display frames. `admit` is asked
    // before each slice and may stop recording; the next call resumes where this one ended.
    struct Slice {
        Pass pass;
        uint32_t first, count;
    };
    using Admit = std::function<bool(const Slice&)>;
    using Mark = std::function<void(const Slice&)>;
    // Records up to one step. Returns true when that step is complete.
    bool recordStep(VkCommandBuffer cmd, const Admit& admit, const Mark& mark);
    void recordFullStep(VkCommandBuffer cmd);
    // Steps until positions, velocities, gravity and the diagnostics belong to the same moment again.
    uint32_t stepsToSync() const;
    bool stepInProgress() const { return cursor_ != 0; }
    // Fraction of the step in progress that is done, given each pass's cost per particle.
    // 1 when idle, and until the drift has moved the particles to their next positions.
    double stepProgress(const std::array<double, kPassCount>& cost) const;

    const vk::Buffer& stateBuffer() const { return state_; }
    const vk::Buffer& snapshotData() const { return snapData_; }
    const vk::Buffer& snapshotHeaders() const { return snapHeaders_; }

    // Buffers the renderer reads.
    struct View {
        const vk::Buffer *config, *pos, *posPrev, *vel, *pred, *thermo, *aux, *surf, *meta, *cold, *state;
    };
    View view() const;
    const vk::Buffer& gravityBuffer() const { return grav_; }  // tests
    const vk::Buffer& accelerationBuffer() const { return acc_; }

private:
    void release();
    void planStep();
    void recordSlice(VkCommandBuffer cmd, const Slice& s);
    void dispatch(VkCommandBuffer cmd, VkPipeline pipeline, uint32_t invocations, const SimPush& push = {});
    void updateState(VkCommandBuffer cmd, size_t offset, const void* data, size_t size);
    void resetState(VkCommandBuffer cmd, const gpu::SimState& from, double nextSnapshot, float velocityKeep);
    void copyParticles(VkCommandBuffer cmd, const vk::Buffer& staging);

    vk::Device& device_;
    const RadixSortPipelines& sortPipelines_;
    SimSettings settings_{};
    gpu::SimConfig cfg_{};
    std::unique_ptr<RadixSort> sort_;

    VkDescriptorSetLayout setLayout_, auxLayout_;
    VkPipelineLayout layout_;
    VkPipeline kickdrift_, keys_, gather_, gatherMeta_, leaf_, upward_, hmax_, groups_, lists_, density_, gravity_, hydro_,
        kick_, diag_, advance_, snapshot_, launch_;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE, keySet_ = VK_NULL_HANDLE, metaSet_ = VK_NULL_HANDLE;

    vk::Buffer config_, state_, pos_, vel_, acc_, pred_, thermo_, aux_, grav_, surf_, meta_, metaTmp_, prev_, nodes_,
        boxes_, cold_, scratch_, list_, listHead_, group_, snapData_, snapHeaders_;

    std::vector<Slice> plan_;  // of the next step
    size_t cursor_ = 0, driftIndex_ = 0;
    uint64_t steps_ = 0;       // since the last upload or launch
    bool primes_ = false, opens_ = false, closes_ = false;  // what the next step does besides stepping
};

}  // namespace theia

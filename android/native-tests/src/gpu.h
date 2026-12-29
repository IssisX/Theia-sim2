// Shared GPU helpers: one validated device per process, buffer download, and a solver wrapper.
#pragma once
#include <cstring>
#include <memory>
#include <span>
#include <vector>

#include "check.h"
#include "core/scenario.h"
#include "gpu/sim.h"
#include "shared/render_types.h"

namespace test {

struct Gpu {
    theia::vk::Device device;
    std::unique_ptr<theia::RadixSortPipelines> sort;
    bool ok = false;
    Gpu() {
        // Device::init drops validation silently when the layer is missing; the tests must not.
        uint32_t n = 0;
        vkEnumerateInstanceLayerProperties(&n, nullptr);
        std::vector<VkLayerProperties> layers(n);
        vkEnumerateInstanceLayerProperties(&n, layers.data());
        bool validation = false;
        for (const VkLayerProperties& l : layers)
            validation |= !std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation");
        if (!validation) {
            std::printf("VK_LAYER_KHRONOS_validation is not installed\n");
            std::exit(1);
        }
        ok = device.init({}, false, true);
        if (ok) sort = std::make_unique<theia::RadixSortPipelines>(device);
    }
};

inline Gpu& gpu() {
    static Gpu g;
    if (!g.ok) {
        std::printf("no Vulkan device: %s\n", g.device.error().c_str());
        std::exit(1);
    }
    return g;
}

#define CHECK_VALIDATION() CHECK(test::gpu().device.validationErrors() == 0)

template <class T>
std::vector<T> download(const theia::vk::Buffer& src, size_t count) {
    auto& dev = gpu().device;
    theia::vk::Buffer staging =
        dev.createBuffer(count * sizeof(T), VK_BUFFER_USAGE_TRANSFER_DST_BIT, theia::vk::Memory::Readback);
    dev.immediate([&](VkCommandBuffer cmd) {
        const VkBufferCopy region{0, 0, count * sizeof(T)};
        vkCmdCopyBuffer(cmd, src.handle, staging.handle, 1, &region);
    });
    dev.invalidate(staging);
    std::vector<T> out(staging.as<T>(), staging.as<T>() + count);
    dev.destroy(staging);
    return out;
}

// What a small shader of the tests says to each case. It has the uniforms of a frame, the cases and a vec4 for each at 0, 1 and 2.
template <class Case>
std::vector<theia::Vec4f> ask(std::span<const uint32_t> spv, const theia::gpu::FrameUniforms& uniforms, const std::vector<Case>& cases) {
    using namespace theia;
    vk::Device& device = gpu().device;
    constexpr auto CS = VK_SHADER_STAGE_COMPUTE_BIT;
    constexpr auto UNIFORM = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, STORAGE = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    const VkDescriptorSetLayoutBinding layoutOf[] = {{0, UNIFORM, 1, CS, nullptr}, {1, STORAGE, 1, CS, nullptr}, {2, STORAGE, 1, CS, nullptr}};
    const VkDescriptorSetLayout setLayout = device.createSetLayout(layoutOf);
    const VkPipelineLayout layout = device.createPipelineLayout({&setLayout, 1}, 0, CS);
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = spv.size_bytes();
    mi.pCode = spv.data();
    VkShaderModule module;
    vkCreateShaderModule(device.handle(), &mi, nullptr, &module);
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    ci.stage.stage = CS;
    ci.stage.module = module;
    ci.stage.pName = "main";
    ci.layout = layout;
    VkPipeline pipeline;
    vkCreateComputePipelines(device.handle(), VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline);
    vkDestroyShaderModule(device.handle(), module, nullptr);

    const size_t n = cases.size();
    vk::Buffer frame = device.createBuffer(sizeof uniforms, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, vk::Memory::Upload);
    vk::Buffer in = device.createBuffer(n * sizeof(Case), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Upload);
    vk::Buffer out = device.createBuffer(n * sizeof(Vec4f), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, vk::Memory::Readback);
    std::memcpy(frame.map, &uniforms, sizeof uniforms);
    std::memcpy(in.map, cases.data(), n * sizeof(Case));
    const VkDescriptorPool pool = device.createPool(1, 2, 1, 0);
    const VkDescriptorSet set = device.allocateSet(pool, setLayout);
    const vk::Binding bound[] = {{0, UNIFORM, &frame}, {1, STORAGE, &in}, {2, STORAGE, &out}};
    device.write(set, bound);
    device.immediate([&](VkCommandBuffer cmd) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
        vkCmdDispatch(cmd, uint32_t(n), 1, 1);
    });
    device.invalidate(out);
    std::vector<Vec4f> result(out.as<Vec4f>(), out.as<Vec4f>() + n);
    for (vk::Buffer* b : {&frame, &in, &out}) device.destroy(*b);
    vkDestroyPipeline(device.handle(), pipeline, nullptr);
    vkDestroyDescriptorPool(device.handle(), pool, nullptr);
    vkDestroyPipelineLayout(device.handle(), layout, nullptr);
    vkDestroyDescriptorSetLayout(device.handle(), setLayout, nullptr);
    return result;
}

struct Meta {
    uint32_t id, bits;
};

// The last shock front that a particle notes in the upper half of its bits, see front.glsl.
struct NotedFront {
    bool any;
    double age, energy;  // the energy's logarithm to the base 2
};
inline NotedFront notedFront(uint32_t bits) {
    const uint32_t f = bits >> 16;
    const double t = double(f & 1023u) / 1023;
    return {f != 0, t * t * FRONT_REACH, double(f >> 10) / 3.75 - 15.5};
}

struct Particles {
    std::vector<theia::Vec4f> pos, vel, pred, thermo, aux, grav, acc, surf;
    std::vector<Meta> meta;
};

// A way to calculate a crash.
struct Way {
    bool shockEngine = false, measuredRock = false;
    const char* name() const { return shockEngine ? measuredRock ? "shock engine, measured rock" : "shock engine" : measuredRock ? "measured rock" : "usual"; }
};
inline constexpr Way kUsual{}, kShockEngine{true, false}, kMeasuredRock{false, true}, kBoth{true, true};

// A launched impact built exactly as the app builds it: stage, upload, settle, launch.
class Sim {
public:
    theia::ImpactParams params;
    theia::Staging staging;
    theia::GpuSim sim;
    theia::vk::Buffer upload;

    static theia::ImpactParams defaults(uint32_t particles, Way way = {}) {
        theia::ImpactParams p;
        p.shockEngine = way.shockEngine;
        p.measuredRock = way.measuredRock;
        p.angleDeg = 45.0f;
        p.velocity = 1.05f;
        p.particleCount = particles;
        return p;
    }

    explicit Sim(const theia::ImpactParams& p, double snapshotInterval = 0.1)
        : params(p), sim(gpu().device, *gpu().sort) {
        theia::SimSettings s;
        s.particles = p.particleCount;
        s.totalMass = double(p.totalMass) / p.unit().mass();
        s.coolingBoost = p.coolingBoost;
        s.shockEngine = p.shockEngine;
        s.small = p.small();
        s.measuredRock = p.measured();
        s.snapshotInterval = snapshotInterval;
        theia::ScenarioBuilder builder;
        staging = builder.stage(params);
        s.target = {theia::toFloat(staging.target.pos), float(staging.target.spin)};
        s.impactor = {theia::toFloat(staging.impactor.pos), float(staging.impactor.spin)};
        sim.configure(s);
        upload = gpu().device.createBuffer(sim.stagingBytes(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                           theia::vk::Memory::Upload);
    }
    ~Sim() { gpu().device.destroy(upload); }

    void place() {
        theia::ScenarioBuilder builder;
        staging = builder.stage(params);
        std::vector<theia::ParticleInit> init;
        builder.particles(init);
        gpu().device.immediate([&](VkCommandBuffer cmd) { sim.recordUpload(cmd, upload, init); });
    }

    void start(int settleCycles) {
        place();
        cycles(settleCycles);
        gpu().device.immediate([&](VkCommandBuffer cmd) {
            sim.recordLaunch(cmd, theia::toFloat(staging.target.vel), theia::toFloat(staging.impactor.vel),
                             staging.approach.contactTime, staging.approach.hits ? staging.approach.impactSpeed : 0.0);
        });
    }

    void cycles(int count) {
        while (count > 0) {
            const int batch = std::min(count, 2);
            gpu().device.immediate([&](VkCommandBuffer cmd) {
                for (int i = 0; i < batch; ++i) sim.recordFullCycle(cmd);
            });
            count -= batch;
        }
    }

    theia::gpu::SimState state() const { return download<theia::gpu::SimState>(sim.stateBuffer(), 1)[0]; }

    Particles particles() const {
        const size_t n = sim.particles();
        const theia::GpuSim::Arrays v = sim.arrays();
        return {download<theia::Vec4f>(*v.pos, n),    download<theia::Vec4f>(*v.vel, n),
                download<theia::Vec4f>(*v.pred, n),   download<theia::Vec4f>(*v.thermo, n),
                download<theia::Vec4f>(*v.aux, n),    download<theia::Vec4f>(*v.grav, n),
                download<theia::Vec4f>(*v.acc, n),    download<theia::Vec4f>(*v.surf, n),
                download<Meta>(*v.meta, n)};
    }
};

inline double totalEnergy(const theia::gpu::SimState& s) {
    return double(s.kinetic) + s.internal + s.potential + s.radiated + s.radiatedLo;
}
inline double simTime(const theia::gpu::SimState& s) { return double(s.timeHi) + s.timeLo; }

}  // namespace test

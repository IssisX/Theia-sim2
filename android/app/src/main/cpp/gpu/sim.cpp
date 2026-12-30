#include "gpu/sim.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstring>

#include "core/rock.h"
#include "core/scenario.h"
#include "core/snapshot.h"
#include "core/strength.h"
#include "core/units.h"
#include "shared/galaxy.h"
#include "shared/hole.h"

namespace theia {
namespace {

constexpr double kGroupTheta = 0.65;        // opening angle seen from the nearest point of a group
constexpr uint32_t kSortEvery = 2;         // cycles between Hilbert re-sorts; order only affects speed
constexpr uint32_t kGatherArrays = 6;
constexpr uint32_t kStressBytes = 48;        // stress as the neighbors see it, then in full, see sim_hydro.glsl
constexpr uint32_t kSharedBuffers = 21, kOwnBuffers = 2;  // that all passes see, and that a single pass may add
static_assert(kSharedBuffers + kOwnBuffers <= vk::kStageBuffers);
static_assert(kMaxParticles <= 1u << 18);  // a group's walk remembers four levels of open nodes, see sim_groups.comp
constexpr double kContactStep = 0.15;     // kernel supports two bodies may close in per step before they touch
constexpr float kListReach = 1.10f;        // room for what moves within a cycle
constexpr float kSettleKeep = 0.90f;
constexpr double kGalaxySmoothing = 1.1;  // fewer neighbors than usual, about 45: clouds between stars are fine and thin

Vec4f spinOf(const BodySpin& s) { return {s.center.x, s.center.y, s.center.z, s.rate}; }

}  // namespace

const char* GpuSim::passName(Pass p) {
    static constexpr std::array names{"sort", "drift", "tree", "search", "density", "hydro", "reach", "groups", "leaves", "lists", "fit", "gravity", "kick", "clock", "finish", "flight"};
    return names[size_t(p)];
}

bool GpuSim::divisible(Pass p) { return portion(p) > 0; }

uint32_t GpuSim::portion(Pass p) {
    switch (p) {
        case Pass::Search: case Pass::Density: case Pass::Hydro: case Pass::Gravity: return kGrain;
        case Pass::Lists: case Pass::Fit: return 4 * kGrain;  // their walks differ most in length
        case Pass::Leaves: return 8 * kGrain;   // one walker for 8 particles
        case Pass::Groups: return 16 * kGrain;  // one for 64
        default: return 0;
    }
}

double GpuSim::stepCost(const std::array<double, kPassCount>& pass) {
    auto of = [&](Pass p) { return pass[size_t(p)]; };
    const double perCycle = of(Pass::Tree) + of(Pass::Reach) + of(Pass::Groups) + of(Pass::Leaves) + of(Pass::Lists) + of(Pass::Fit) + of(Pass::Gravity) + of(Pass::Finish) +
                            of(Pass::Sort) / kSortEvery + of(Pass::Clock) * (kCycle - 1);
    return of(Pass::Drift) + of(Pass::Density) + of(Pass::Hydro) + of(Pass::Kick) + perCycle / kCycle;
}

GpuSim::GpuSim(vk::Device& device, const RadixSortPipelines& sort) : device_(device), sortPipelines_(sort) {
    std::vector<VkDescriptorSetLayoutBinding> b;
    b.push_back({0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    for (uint32_t i = 1; i <= kSharedBuffers; ++i)
        b.push_back({i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
    setLayout_ = device.createSetLayout(b);
    const VkDescriptorSetLayoutBinding aux[] = {
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
    auxLayout_ = device.createSetLayout(aux);
    const VkDescriptorSetLayout layouts[] = {setLayout_, auxLayout_};
    layout_ = device.createPipelineLayout(layouts, sizeof(SimPush), VK_SHADER_STAGE_COMPUTE_BIT);
    kickdrift_ = device.createCompute("sim_kickdrift.comp", layout_);
    kickdriftHoles_ = device.createCompute("sim_kickdrift_holes.comp", layout_);
    axes_ = device.createCompute("sim_axes.comp", layout_);
    keys_ = device.createCompute("sim_keys.comp", layout_);
    gather_ = device.createCompute("sim_gather.comp", layout_);
    gatherMeta_ = device.createCompute("sim_gathermeta.comp", layout_);
    gatherStrain_ = device.createCompute("sim_gatherstrain.comp", layout_);
    leaf_ = device.createCompute("sim_leaf.comp", layout_);
    upward_ = device.createCompute("sim_upward.comp", layout_);
    hmax_ = device.createCompute("sim_hmax.comp", layout_);
    groups_ = device.createCompute("sim_groups.comp", layout_);
    leaves_ = device.createCompute("sim_leaves.comp", layout_);
    lists_ = device.createCompute("sim_lists.comp", layout_);
    fit_ = device.createCompute("sim_fit.comp", layout_);
    density_ = device.createCompute("sim_density.comp", layout_);
    densityRock_ = device.createCompute("sim_density_rock.comp", layout_);
    densityGas_ = device.createCompute("sim_density_gas.comp", layout_);
    gravity_ = device.createCompute("sim_gravity.comp", layout_);
    hydro_ = device.createCompute("sim_hydro.comp", layout_);
    hydroShock_ = device.createCompute("sim_hydro_shock.comp", layout_);
    hydroStrength_ = device.createCompute("sim_hydro_strength.comp", layout_);
    gatherStress_ = device.createCompute("sim_gatherstress.comp", layout_);
    kick_ = device.createCompute("sim_kick.comp", layout_);
    kickRock_ = device.createCompute("sim_kick_rock.comp", layout_);
    kickGas_ = device.createCompute("sim_kick_gas.comp", layout_);
    holes_ = device.createCompute("sim_holes.comp", layout_);
    diag_ = device.createCompute("sim_diag.comp", layout_);
    diagRock_ = device.createCompute("sim_diag_rock.comp", layout_);
    diagGas_ = device.createCompute("sim_diag_gas.comp", layout_);
    advance_ = device.createCompute("sim_advance.comp", layout_);
    front_ = device.createCompute("sim_front.comp", layout_);
    snapshot_ = device.createCompute("sim_snapshot.comp", layout_);
    snapshotStress_ = device.createCompute("sim_snapstress.comp", layout_);
    launch_ = device.createCompute("sim_launch.comp", layout_);
    flight_ = device.createCompute("sim_flight.comp", layout_);
    path_ = device.createCompute("sim_path.comp", layout_);
    galaxy_ = {device.createCompute("galaxy_keys.comp", layout_), device.createCompute("galaxy_groups.comp", layout_),
               device.createCompute("galaxy_leaves.comp", layout_), device.createCompute("galaxy_density.comp", layout_),
               device.createCompute("galaxy_gravity.comp", layout_), device.createCompute("galaxy_kick.comp", layout_),
               device.createCompute("galaxy_diag.comp", layout_), device.createCompute("galaxy_shine.comp", layout_)};
}

GpuSim::~GpuSim() {
    release();
    for (VkPipeline p : {kickdrift_, kickdriftHoles_, axes_, keys_, gather_, gatherMeta_, gatherStrain_, leaf_, upward_, hmax_, groups_, leaves_, lists_, fit_, density_, densityRock_, densityGas_, gravity_,
                         hydro_, hydroShock_, hydroStrength_, gatherStress_, kick_, kickRock_, kickGas_, holes_, diag_, diagRock_, diagGas_, advance_, front_, snapshot_, snapshotStress_, launch_, flight_, path_,
                         galaxy_.keys, galaxy_.groups, galaxy_.leaves, galaxy_.density, galaxy_.gravity, galaxy_.kick, galaxy_.diag, galaxy_.shine})
        vkDestroyPipeline(device_.handle(), p, nullptr);
    vkDestroyPipelineLayout(device_.handle(), layout_, nullptr);
    vkDestroyDescriptorSetLayout(device_.handle(), setLayout_, nullptr);
    vkDestroyDescriptorSetLayout(device_.handle(), auxLayout_, nullptr);
}

void GpuSim::release() {
    sort_.reset();
    if (pool_) vkDestroyDescriptorPool(device_.handle(), pool_, nullptr);
    pool_ = VK_NULL_HANDLE;
    for (vk::Buffer* b : {&config_, &state_, &pos_, &vel_, &acc_, &pred_, &thermo_, &aux_, &grav_, &surf_, &meta_,
                          &metaTmp_, &ledger_, &ledgerTmp_, &paths_, &fronts_, &nodes_, &boxes_, &cold_, &scratch_, &list_, &listHead_, &group_, &leafLists_, &mates_, &strain_, &strainOf_, &fell_, &stress_, &stressOf_, &snapData_, &snapStress_,
                          &snapHeaders_})
        device_.destroy(*b);
}

void GpuSim::configure(const SimSettings& s) {
    const bool renew = !madeFor(s.particles, s.small);
    settings_ = s;
    const uint32_t n = s.particles;

    gpu::SimConfig& c = cfg_;
    c = {};
    c.n = n;
    uint32_t count = n;
    do {
        count = (count + TREE_ARITY - 1) / TREE_ARITY;
        c.level[c.levels++] = {c.nodeCount, count, 0, 0};
        c.nodeCount += count;
    } while (count > 1);
    const double m = s.totalMass / n;
    const double spacing = usualSpacing(m, s.stars);
    c.particleMass = float(m);
    c.eps2 = float(std::pow(kSoftening * spacing, 2));
    c.invTheta = 1.0f / s.theta;
    c.eta = float(kSmoothing);
    c.hMax = 1.2f;
    c.hFloor = float(0.15 * spacing);
    c.listReach = kListReach;
    c.substeps = float(kCycle);
    c.groupOpen = float(std::pow(s.theta / kGroupTheta, 2));
    c.walkerRoom = (n / WALKER_SHARE + 63) / 64 * 64;
    c.alphaVisc = 1.5f;
    c.betaVisc = 3.0f;
    c.cfl = s.cfl;
    c.dtMax = 0.05f;
    c.dtMin = 2.0e-4f;
    c.speedStep = 1.0f / 32768;
    c.pushDrop = 12;
    if (s.stars) {
        c.hMax = 16.0f;  // streams of gas get a hundred times as thin as rock
        c.pushDrop = 13;
    }
    // Specific cooling rate for area 4 pi h^2 per mass, converted from W/m^2 to code units.
    const units::Unit unit{s.stars ? units::kStarLength : s.small ? units::kSmallLength : 1.0};
    const double fluxUnit = units::kEarthMassKg * units::kEnergyJkg /
                            (units::kEarthRadiusM * units::kEarthRadiusM * units::kTimeS) * unit.mass();
    c.coolingK = float(4.0 * kPi * units::kStefanBoltzmann / fluxUnit * s.coolingBoost);
    c.spaceK = 250.0f;
    c.minK = kColdestK;
    const MaterialSet& set = materials(s.small);
    c.mat[kSilicate] = set.mat[kSilicate];
    c.mat[kIron] = set.mat[kIron];
    c.holes = uint32_t(std::min<size_t>(s.holes.size(), MAX_POINTS));
    c.horizonPerMass = float(2.0 / (unit.light() * unit.light()));
    if (c.holes) {
        // Room for the speed at which matter goes over the edge of a hole.
        double most = 0;
        for (const gpu::Hole& h : s.holes) most = std::max(most, 2.0 * double(h.mass) * -double(holeDepth(h.horizon / h.reach)) / double(h.reach));
        while (c.speedStep * 1048575.0f < 1.5 * std::sqrt(most)) c.speedStep *= 2;
        if (!s.stars) c.hMax = 4.0f;
        c.dtMin = 2.0e-5f;
    }
    c.wideSteps = s.stars || c.holes ? 1.0f : 0.0f;
    c.rhoScale = s.stars || c.holes ? 256.0f : 1.0f;  // half floats hold no gas as thin as there is in torn stars
    c.listed = n;
    c.totalMass = float(s.totalMass);
    if (const GalaxySorts& g = s.galaxies; g.gas) {
        c.listed = g.gas;
        c.starsEnd = g.starsEnd;
        c.totalMass = float(g.totalMass(n));
        c.sortMass = {float(g.mass[0]), float(g.mass[1]), float(g.mass[2]), 0};
        c.particleMass = float(g.mass[0]);
        c.eps2 = float(g.softness * g.softness);
        c.darkEps2 = float(g.darkSoftness * g.darkSoftness);
        c.eta = float(kGalaxySmoothing);
        c.hFloor = float(0.5 * g.softness);
        c.hMax = 0.5f;
        c.alphaVisc = 1.0f;
        c.betaVisc = 2.0f;
        c.dtMax = 0.05f;
        c.dtMin = 2.0e-3f;
        c.wideSteps = 1.0f;
        c.rhoScale = 256.0f;
        c.walkerRoom = (g.gas / WALKER_SHARE + 63) / 64 * 64;
    }
    for (uint32_t l = 0, holds = c.listed; l < c.levels; ++l) c.level[l].z = holds = (holds + TREE_ARITY - 1) / TREE_ARITY;

    if (renew) {
        release();
        constexpr VkBufferUsageFlags kStorage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        constexpr VkBufferUsageFlags kCopy = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        // One more than there are particles: slot n is the void particle that fills neighbor rows.
        auto particleBuffer = [&](uint32_t bytes) {
            return device_.createBuffer((VkDeviceSize(n) + 1) * bytes, kStorage | kCopy, vk::Memory::Device);
        };
        config_ = device_.createBuffer(sizeof(gpu::SimConfig), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | kCopy,
                                       vk::Memory::Device);
        state_ = device_.createBuffer(sizeof(gpu::SimState), kStorage | kCopy | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                                      vk::Memory::Device);
        pos_ = particleBuffer(16);
        vel_ = particleBuffer(16);
        acc_ = particleBuffer(16);
        pred_ = particleBuffer(16);
        thermo_ = particleBuffer(16);
        aux_ = particleBuffer(16);
        grav_ = particleBuffer(16);
        surf_ = particleBuffer(16);
        mates_ = particleBuffer(16);
        strain_ = particleBuffer(16);
        strainOf_ = particleBuffer(16);
        meta_ = particleBuffer(8);
        metaTmp_ = particleBuffer(8);
        ledger_ = particleBuffer(4);
        ledgerTmp_ = particleBuffer(4);
        fell_ = device_.createBuffer(16 * (1 + VkDeviceSize(n + 63) / 64 * MAX_POINTS), kStorage | kCopy, vk::Memory::Device);  // see sim_holes.comp
        paths_ = particleBuffer(16 * PATH_VEC4S);
        fronts_ = particleBuffer(16);
        scratch_ = particleBuffer(16 * kGatherArrays);
        nodes_ = device_.createBuffer(VkDeviceSize(c.nodeCount + 1) * 32, kStorage | kCopy, vk::Memory::Device);
        boxes_ = device_.createBuffer(VkDeviceSize(c.nodeCount) * 32, kStorage, vk::Memory::Device);
        list_ = device_.createBuffer(VkDeviceSize((n + 63) / 64) * 64 * LIST_ROWS * 16, kStorage | kCopy, vk::Memory::Device);
        listHead_ = device_.createBuffer(VkDeviceSize(2 * n + (n / WALKER_SHARE + 63) / 64 * 64 + 2) * 8, kStorage | kCopy, vk::Memory::Device);  // see queueSlot() in sim_common.glsl
        group_ = device_.createBuffer(VkDeviceSize(c.level[GROUP_LEVEL].y) * GROUP_ROWS * 16, kStorage | kCopy,
                                      vk::Memory::Device);
        leafLists_ = device_.createBuffer(VkDeviceSize(c.level[GROUP_LEVEL].y) * TREE_ARITY * LEAF_ROWS * 16, kStorage | kCopy,
                                          vk::Memory::Device);
        cold_ = device_.createBuffer(2 * COLD_SAMPLES * 4 + rockWords().size_bytes(), kStorage, vk::Memory::Upload);
        for (int k = 0; k < 2; ++k)
            std::memcpy(cold_.as<float>() + k * COLD_SAMPLES, set.cold[size_t(k)].data(), COLD_SAMPLES * 4);
        std::memcpy(cold_.as<float>() + 2 * COLD_SAMPLES, rockWords().data(), rockWords().size_bytes());
        snapData_ = device_.createBuffer(VkDeviceSize(n) * SNAPSHOT_WORDS * 4 * SNAPSHOT_SLOTS, kStorage,
                                         vk::Memory::Readback);
        snapHeaders_ = device_.createBuffer(sizeof(gpu::SimState) * SNAPSHOT_SLOTS, kStorage, vk::Memory::Readback);
        sort_ = std::make_unique<RadixSort>(device_, sortPipelines_, n, 30);

        pool_ = device_.createPool(10, kSharedBuffers + 9 * kOwnBuffers, 1, 0);
        set_ = device_.allocateSet(pool_, setLayout_);
        constexpr auto S = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        const vk::Buffer* order = &sort_->outputValues();
        const vk::Binding b[] = {{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &config_},
                                 {1, S, &state_}, {2, S, &pos_}, {3, S, &vel_}, {4, S, &acc_}, {5, S, &pred_},
                                 {6, S, &thermo_}, {7, S, &aux_}, {8, S, &grav_}, {9, S, &surf_}, {10, S, &meta_},
                                 {11, S, &ledger_}, {12, S, &nodes_}, {13, S, &boxes_}, {14, S, &cold_},
                                 {15, S, &scratch_}, {16, S, order}, {17, S, &list_}, {18, S, &listHead_},
                                 {19, S, &mates_}, {20, S, &group_}, {21, S, &leafLists_}};
        device_.write(set_, b);
        keySet_ = device_.allocateSet(pool_, auxLayout_);
        const vk::Binding kb[] = {{0, S, &sort_->inputKeys()}, {1, S, &sort_->inputValues()}};
        device_.write(keySet_, kb);
        metaSet_ = device_.allocateSet(pool_, auxLayout_);
        const vk::Binding mb[] = {{0, S, &metaTmp_}, {1, S, &ledgerTmp_}};
        device_.write(metaSet_, mb);
        pathSet_ = device_.allocateSet(pool_, auxLayout_);
        const vk::Binding pb[] = {{0, S, &paths_}, {1, S, &paths_}};
        device_.write(pathSet_, pb);
        frontSet_ = device_.allocateSet(pool_, auxLayout_);
        const vk::Binding fb[] = {{0, S, &fronts_}, {1, S, &fronts_}};
        device_.write(frontSet_, fb);
        strainSet_ = device_.allocateSet(pool_, auxLayout_);
        const vk::Binding eb[] = {{0, S, &strain_}, {1, S, &strainOf_}};
        device_.write(strainSet_, eb);
        fellSet_ = device_.allocateSet(pool_, auxLayout_);
        const vk::Binding hb[] = {{0, S, &fell_}, {1, S, &fell_}};
        device_.write(fellSet_, hb);
        snapSet_ = device_.allocateSet(pool_, auxLayout_);
        const vk::Binding sb[] = {{0, S, &snapData_}, {1, S, &snapHeaders_}};
        device_.write(snapSet_, sb);
        // resetState() leaves the snapshot counters alone, so they need a defined start.
        device_.immediate([&](VkCommandBuffer cmd) { vkCmdFillBuffer(cmd, state_.handle, 0, VK_WHOLE_SIZE, 0); });
        if (s.small) makeStress();
    }
    cycles_ = 0;
    legs_.clear();
    planCycle();
}

// Only small worlds need the room for it.
void GpuSim::makeStress() {
    for (vk::Buffer* b : {&stress_, &stressOf_})
        *b = device_.createBuffer((VkDeviceSize(cfg_.n) + 1) * kStressBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                  VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Device);
    snapStress_ = device_.createBuffer(VkDeviceSize(cfg_.n) * STRESS_WORDS * 4 * SNAPSHOT_SLOTS, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                       vk::Memory::Readback);
    constexpr auto S = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    stressSet_ = device_.allocateSet(pool_, auxLayout_);
    const vk::Binding b[] = {{0, S, &stress_}, {1, S, &stressOf_}};
    device_.write(stressSet_, b);
    snapStressSet_ = device_.allocateSet(pool_, auxLayout_);
    const vk::Binding sb[] = {{0, S, &stress_}, {1, S, &snapStress_}};
    device_.write(snapStressSet_, sb);
}

GpuSim::View GpuSim::view() const {
    return {&config_, &paths_, &cold_};
}

// Staging layout per particle: pos+mass (16), vel+u (16), pred v+h (16), aux (16), meta (8), if seen thermo (16) and
// surf (16), and behind these in small worlds the stress (32).
void GpuSim::copyParticles(VkCommandBuffer cmd, const vk::Buffer& staging, bool seen, bool stressed) {
    const VkDeviceSize n = cfg_.n;
    struct Copy { const vk::Buffer* dst; VkDeviceSize offset, size; };
    std::vector<Copy> copies = {{&pos_, 0, 16 * n}, {&vel_, 16 * n, 16 * n}, {&pred_, 32 * n, 16 * n},
                                {&aux_, 48 * n, 16 * n}, {&meta_, 64 * n, 8 * n}};
    if (seen) copies.insert(copies.end(), {{&thermo_, 72 * n, 16 * n}, {&surf_, 88 * n, 16 * n}});
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
                VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    for (const auto& c : copies) {
        const VkBufferCopy region{c.offset, 0, c.size};
        vkCmdCopyBuffer(cmd, staging.handle, c.dst->handle, 1, &region);
    }
    vkCmdUpdateBuffer(cmd, config_.handle, 0, sizeof cfg_, &cfg_);
    vkCmdFillBuffer(cmd, acc_.handle, 0, VK_WHOLE_SIZE, 0);
    for (const vk::Buffer* b : {&thermo_, &surf_}) vkCmdFillBuffer(cmd, b->handle, seen ? 16 * n : 0, VK_WHOLE_SIZE, 0);
    for (const vk::Buffer* b : {&grav_, &ledger_, &listHead_, &mates_, &fell_}) vkCmdFillBuffer(cmd, b->handle, 0, VK_WHOLE_SIZE, 0);
    strainKnown_ = false;
    stressKnown_ = stressTaken_ = stressed;
    if (stressed) {  // everybody's own, behind what neighbors see of it. The void has none
        vkCmdFillBuffer(cmd, stress_.handle, 0, 16 * (n + 1), 0);
        vkCmdFillBuffer(cmd, stressOf_.handle, 16 * n, 16, 0);
        const VkBufferCopy own{104 * n, 16 * (n + 1), 32 * n};
        vkCmdCopyBuffer(cmd, staging.handle, stress_.handle, 1, &own);
    }
    // The void particle: massless and far from everything.
    const Vec4f away{1e6f, 1e6f, 1e6f, 0};
    vkCmdUpdateBuffer(cmd, pos_.handle, 16 * n, 16, &away);
    const Vec4f voidCell[2] = {away, {}};
    vkCmdUpdateBuffer(cmd, nodes_.handle, VkDeviceSize(cfg_.nodeCount) * 32, 32, voidCell);
    cycles_ = 0;
    legs_.clear();
    planCycle();
}

void GpuSim::updateState(VkCommandBuffer cmd, size_t offset, const void* data, size_t size) {
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
                VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    vkCmdUpdateBuffer(cmd, state_.handle, offset, size, data);
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
}

void GpuSim::resetState(VkCommandBuffer cmd, const gpu::SimState& from, double nextSnapshot, float keep) {
    gpu::SimState s{};
    s.timeHi = from.timeHi;
    s.timeLo = from.timeLo;
    s.step = from.step;
    s.dtCandidate = 0x7F7FFFFFu;
    s.velocityKeep = keep;
    s.snapNext = float(nextSnapshot);
    s.snapInterval = keep == 1.0f ? float(settings_.snapshotInterval) : 0.0f;
    s.dispatchY = s.dispatchZ = 1;
    s.radiated = from.radiated;
    s.radiatedLo = from.radiatedLo;
    s.dissipated = from.dissipated;
    s.dissipatedLo = from.dissipatedLo;
    s.approachEnd = from.approachEnd;
    s.approachStep = from.approachStep;
    s.engines = from.engines;
    s.living = from.living;
    std::copy(std::begin(from.hole), std::end(from.hole), std::begin(s.hole));
    // The snapshot counters survive: the host tracks them across launches.
    constexpr size_t kCounters = offsetof(gpu::SimState, snapCount), kAfter = offsetof(gpu::SimState, dispatchX);
    updateState(cmd, 0, &s, kCounters);
    updateState(cmd, kAfter, reinterpret_cast<const char*>(&s) + kAfter, sizeof s - kAfter);
    told_ = {};
}

// The state of a run that has not begun.
gpu::SimState GpuSim::beginning() const {
    gpu::SimState s{};
    s.living = cfg_.n;
    std::copy_n(settings_.holes.begin(), cfg_.holes, std::begin(s.hole));
    return s;
}

void GpuSim::recordHoles(VkCommandBuffer cmd, const std::vector<gpu::Hole>& holes) {
    settings_.holes = holes;
    const gpu::SimState s = beginning();
    updateState(cmd, offsetof(gpu::SimState, hole), s.hole, sizeof s.hole);
}

void GpuSim::recordUpload(VkCommandBuffer cmd, const vk::Buffer& staging, const std::vector<ParticleInit>& p) {
    const size_t n = cfg_.n;
    const bool galaxies = settings_.galaxies.gas > 0;
    char* base = staging.as<char>();
    auto* pos = reinterpret_cast<Vec4f*>(base);
    auto* vel = reinterpret_cast<Vec4f*>(base + 16 * n);
    auto* pred = reinterpret_cast<Vec4f*>(base + 32 * n);
    auto* aux = reinterpret_cast<Vec4f*>(base + 48 * n);
    auto* meta = reinterpret_cast<uint32_t*>(base + 64 * n);
    auto* thermo = reinterpret_cast<Vec4f*>(base + 72 * n);
    auto* surf = reinterpret_cast<Vec4f*>(base + 88 * n);
    for (size_t i = 0; i < n; ++i) {
        const ParticleInit& q = p[i];
        const float mass = galaxies ? float(settings_.galaxies.massOf(uint32_t(i))) : cfg_.particleMass;
        const float h = std::min(cfg_.eta * std::cbrt(mass / q.rho), cfg_.hMax);
        pos[i] = {q.pos.x, q.pos.y, q.pos.z, mass};
        vel[i] = {q.vel.x, q.vel.y, q.vel.z, q.u};
        pred[i] = {q.vel.x, q.vel.y, q.vel.z, h};
        aux[i] = {q.u, q.tempK, 0, 0};
        meta[2 * i] = uint32_t(i);
        meta[2 * i + 1] = q.material | (q.phase << 8) | (i < settings_.galaxies.gas ? calmShine(q.foundRho) << 16 : 0u);
        thermo[i] = {q.foundRho, 0, 0, 0};
        surf[i] = {q.surface.x, q.surface.y, q.surface.z, length(q.surface)};
    }
    copyParticles(cmd, staging, true);
    // Planets and stars come to rest first. In a galaxy everything is on its way already, but nothing is recorded yet.
    resetState(cmd, beginning(), 0.0, kSettleKeep);
    if (const float keep = 1.0f; galaxies) updateState(cmd, offsetof(gpu::SimState, velocityKeep), &keep, 4);
    recordPath(cmd, true);
}

void GpuSim::recordRestore(VkCommandBuffer cmd, const vk::Buffer& staging, const ParticleState& s,
                           const gpu::SimState& at, double nextSnapshot) {
    const size_t n = cfg_.n;
    char* base = staging.as<char>();
    auto* pred = reinterpret_cast<Vec4f*>(base + 32 * n);
    auto* aux = reinterpret_cast<Vec4f*>(base + 48 * n);
    auto* meta = reinterpret_cast<uint32_t*>(base + 64 * n);
    std::memcpy(base, s.posMass.data(), 16 * n);
    std::memcpy(base + 16 * n, s.velU.data(), 16 * n);
    for (size_t i = 0; i < n; ++i) {
        const bool swallowed = s.posMass[i].w == 0;
        const float h = swallowed ? cfg_.hFloor : std::clamp(cfg_.eta * std::cbrt(s.posMass[i].w / s.rho[i]), cfg_.hFloor, cfg_.hMax);
        pred[i] = {s.velU[i].x, s.velU[i].y, s.velU[i].z, h};
        aux[i] = {s.velU[i].w, 0, 0, 0};
        meta[2 * i] = uint32_t(i);
        meta[2 * i + 1] = s.material[i];
    }
    const bool stressed = settings_.small && s.stress.size() == n * STRESS_WORDS;
    if (stressed) {
        auto* own = reinterpret_cast<Vec4f*>(base + 104 * n);  // as in sim_hydro.glsl
        for (size_t i = 0; i < n; ++i) {
            const std::array<float, 6> t = decodeStress(s.stress[i * STRESS_WORDS], s.stress[i * STRESS_WORDS + 1]);
            own[2 * i] = {t[0], t[1], t[2], t[3]};
            own[2 * i + 1] = {t[4], t[5], 0, 0};
        }
    }
    copyParticles(cmd, staging, false, stressed);
    gpu::SimState from = at;
    from.living = uint32_t(std::count_if(s.posMass.begin(), s.posMass.end(), [](const Vec4f& p) { return p.w > 0; }));
    resetState(cmd, from, nextSnapshot, 1.0f);
}

void GpuSim::recordSettleMode(VkCommandBuffer cmd) {
    const float keep = kSettleKeep, noSnapshots = 0.0f;
    updateState(cmd, offsetof(gpu::SimState, velocityKeep), &keep, 4);
    updateState(cmd, offsetof(gpu::SimState, snapInterval), &noSnapshots, 4);
}

// To the particles of each body its own.
void GpuSim::moveBodies(VkCommandBuffer cmd, std::span<const Vec3f> ways, bool shift) {
    vk::computeBarrier(cmd);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &set_, 0, nullptr);
    for (uint32_t k = 0; k < ways.size(); ++k) {
        SimPush push;
        push.a = shift;
        push.b = k;
        push.v0 = {ways[k].x, ways[k].y, ways[k].z, 0};
        push.v2 = spinOf(k == 0 ? settings_.target : k == 1 ? settings_.impactor : BodySpin{});
        dispatch(cmd, launch_, cfg_.n, push);  // each writes its own particles, but asks every one whose it is
        vk::computeBarrier(cmd);
    }
}

void GpuSim::recordLaunch(VkCommandBuffer cmd, std::span<const Vec3f> velocities, double contactTime, double contactSpeed) {
    moveBodies(cmd, velocities, false);
    gpu::SimState start = beginning();
    if (contactSpeed > 0) {
        const double support = 2.0 * kSmoothing * std::cbrt(cfg_.particleMass / kSurfaceDensity);
        start.approachEnd = float(contactTime + 2.0 * support / contactSpeed);
        start.approachStep = float(kContactStep * support / contactSpeed);
    }
    resetState(cmd, start, 0.0, 1.0f);
    cycles_ = 0;
    legs_.clear();
    planCycle();
}

void GpuSim::recordTranslate(VkCommandBuffer cmd, std::span<const Vec3f> shifts) {
    moveBodies(cmd, shifts, true);
    recordPath(cmd, true);
    planCycle();
}

void GpuSim::recordPath(VkCommandBuffer cmd, bool still) {
    SimPush push;
    push.a = still;
    const VkDescriptorSet sets[] = {set_, pathSet_};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 2, sets, 0, nullptr);
    dispatch(cmd, path_, cfg_.n, push);
    vk::computeBarrier(cmd);
}

void GpuSim::recordSnapshot(VkCommandBuffer cmd, uint32_t taken) {
    const uint32_t slot = taken % SNAPSHOT_SLOTS, count = taken + 1;
    updateState(cmd, offsetof(gpu::SimState, snapSlot), &slot, 4);
    updateState(cmd, offsetof(gpu::SimState, snapCount), &count, 4);
    const VkDescriptorSet sets[] = {set_, snapSet_};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 2, sets, 0, nullptr);
    dispatch(cmd, snapshot_, cfg_.n);
    if (settings_.small) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &snapStressSet_, 0, nullptr);
        dispatch(cmd, snapshotStress_, cfg_.n);
    }
    vk::computeBarrier(cmd);
}

gpu::Touch GpuSim::touchOf(double at, double over, double speed, double density) const {
    const double support = 2.0 * kSmoothing * std::cbrt(cfg_.particleMass / density);
    return {float(at), float(over + 2.0 * support / speed), float(kContactStep * support / speed), 0};
}

void GpuSim::recordTouches(VkCommandBuffer cmd, std::span<const gpu::Touch> touches) {
    std::array<gpu::Touch, MAX_TOUCHES> all{};
    std::copy_n(touches.begin(), std::min(touches.size(), all.size()), all.begin());
    if (std::memcmp(&all, &told_, sizeof all) == 0) return;
    told_ = all;
    updateState(cmd, offsetof(gpu::SimState, touch), &all, sizeof all);
}

void GpuSim::recordSnapshotAck(VkCommandBuffer cmd, uint32_t consumed) {
    updateState(cmd, offsetof(gpu::SimState, snapAck), &consumed, 4);
}

void GpuSim::recordSnapshotInterval(VkCommandBuffer cmd, double interval) {
    settings_.snapshotInterval = interval;
    const float value = float(interval);
    updateState(cmd, offsetof(gpu::SimState, snapInterval), &value, 4);
}

double GpuSim::progress(const std::array<double, kPassCount>& cost) const {
    double done = 0, total = 0;
    for (size_t i = 0; i < plan_.size(); ++i) {
        const double c = cost[size_t(plan_[i].pass)] * plan_[i].count;
        total += c;
        if (i < cursor_) done += c;
        else if (i == cursor_) done += cost[size_t(plan_[i].pass)] * offset_;
    }
    return total > 0 ? done / total : 0.0;
}

// Without a source the target becomes zero: the speed changes nowhere, or there is no stress.
void GpuSim::copyOver(VkCommandBuffer cmd, const vk::Buffer* from, const vk::Buffer& to, VkDeviceSize bytes) {
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
    const VkBufferCopy region{0, 0, bytes};
    if (from) vkCmdCopyBuffer(cmd, from->handle, to.handle, 1, &region);
    else vkCmdFillBuffer(cmd, to.handle, 0, VK_WHOLE_SIZE, 0);
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
}

void GpuSim::dispatch(VkCommandBuffer cmd, VkPipeline pipeline, uint32_t invocations, const SimPush& push) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
    vkCmdDispatch(cmd, (invocations + 63) / 64, 1, 1);
}

// See sim_holes.comp.
void GpuSim::recordHolePass(VkCommandBuffer cmd, bool drift) {
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &fellSet_, 0, nullptr);
    SimPush push;
    if (!drift) {
        const uint32_t rows = HOLE_ROWS * cfg_.holes, partials = (cfg_.n + 63) / 64, tops = (partials + 63) / 64;
        push.a = 1;
        dispatch(cmd, holes_, partials, push);
        vk::computeBarrier(cmd);
        push.a = 2;
        push.count = partials;
        push.b = partials * rows;
        dispatch(cmd, holes_, tops, push);
        vk::computeBarrier(cmd);
        push.a = 3;
        push.first = push.b;
        push.count = tops;
    }
    dispatch(cmd, holes_, 1, push);
    vk::computeBarrier(cmd);
}

// Invocations for the last `count` particles and, in workgroups behind them, the queue of walkers.
uint32_t GpuSim::withWalkers(uint32_t count) const { return (count + 63) / 64 * 64 + cfg_.walkerRoom; }

uint32_t GpuSim::sizeOf(Pass p) const {
    switch (p) {
        case Pass::Search: case Pass::Density: case Pass::Hydro: case Pass::Lists: case Pass::Fit: return cfg_.listed;
        default: return cfg_.n;
    }
}

void GpuSim::fly(std::vector<FlightPoint> legs) {
    if (settings_.small && legs.size() > 1) legs_ = std::move(legs);
}

// The first cycle after an upload or launch is a single step of length zero. It finds the forces
// everything else starts from, and its smoothing lengths need a full search because no list exists yet.
// So does the last leg of a flight, for that matter is somewhere else then. The legs before it only move the bodies.
void GpuSim::planCycle() {
    cursor_ = 0;
    offset_ = 0;
    plan_.clear();
    auto add = [&](Pass p, bool flag = false) { plan_.push_back({p, 0, sizeOf(p), flag}); };
    // What a hole swallows has to leave the order of the tree before the next tree is made.
    const bool flies = flying(), lands = flies && cycles_ + 1 == legs_.size();
    if (flies && !lands) return add(Pass::Flight);
    const bool first = cycles_ == 0 || lands, sorts = first || cfg_.holes > 0 || cycles_ % kSortEvery == 0;
    for (uint32_t step = first ? kCycle : 1; step <= kCycle; ++step) {
        const bool opens = first || step == 1, closes = step == kCycle;
        add(lands ? Pass::Flight : Pass::Drift, opens);
        if (closes) {
            if (sorts) add(Pass::Sort);
            add(Pass::Tree);
            if (first) add(Pass::Search);
            add(Pass::Reach);
            add(Pass::Groups, sorts);
            add(Pass::Leaves, sorts);
            add(Pass::Lists);
            add(Pass::Fit);
            add(Pass::Gravity);
        }
        if (!first) add(Pass::Density, closes);
        add(Pass::Hydro, closes);
        add(Pass::Kick, closes);
        add(closes ? Pass::Finish : Pass::Clock);
    }
}

// The clock says whether one is due.
void GpuSim::recordDueSnapshot(VkCommandBuffer cmd) {
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &snapSet_, 0, nullptr);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, snapshot_);
    vkCmdDispatchIndirect(cmd, state_.handle, offsetof(gpu::SimState, dispatchX));
    if (settings_.small) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &snapStressSet_, 0, nullptr);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, snapshotStress_);
        vkCmdDispatchIndirect(cmd, state_.handle, offsetof(gpu::SimState, dispatchX));
    }
    vk::computeBarrier(cmd);
}

void GpuSim::recordSlice(VkCommandBuffer cmd, const Slice& s) {
    const uint32_t n = cfg_.n;
    SimPush push;
    push.first = s.first;
    push.count = s.count;
    push.a = s.flag;
    const bool last = s.first + s.count == sizeOf(s.pass);  // the slices of a pass are independent of each other
    const bool galaxies = settings_.galaxies.gas > 0;
    switch (s.pass) {
        case Pass::Sort: {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &keySet_, 0, nullptr);
            for (push.a = 0; push.a < 4; ++push.a) {
                dispatch(cmd, axes_, push.a == 0 ? AXIS_ROWS : push.a == 1 ? n : 64, push);
                vk::computeBarrier(cmd);
            }
            dispatch(cmd, galaxies ? galaxy_.keys : keys_, n);
            vk::computeBarrier(cmd);
            sort_->record(cmd, n);
            const VkDescriptorSet sets[] = {set_, metaSet_};
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 2, sets, 0, nullptr);
            dispatch(cmd, gather_, n);
            dispatch(cmd, gatherMeta_, n);
            vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT);
            const vk::Buffer* targets[kGatherArrays] = {&pos_, &vel_, &pred_, &thermo_, &aux_, &surf_};
            for (uint32_t k = 0; k < kGatherArrays; ++k) {
                const VkBufferCopy region{VkDeviceSize(k) * n * 16, 0, VkDeviceSize(n) * 16};
                vkCmdCopyBuffer(cmd, scratch_.handle, targets[k]->handle, 1, &region);
            }
            const VkBufferCopy metas{0, 0, VkDeviceSize(n) * 8}, ledgers{0, 0, VkDeviceSize(n) * 4};
            vkCmdCopyBuffer(cmd, metaTmp_.handle, meta_.handle, 1, &metas);
            vkCmdCopyBuffer(cmd, ledgerTmp_.handle, ledger_.handle, 1, &ledgers);
            vk::barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
            if (strainKnown_) {
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &strainSet_, 0, nullptr);
                dispatch(cmd, gatherStrain_, n);
                copyOver(cmd, &strainOf_, strain_, VkDeviceSize(n) * 16);
            }
            if (stressKnown_) {
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &stressSet_, 0, nullptr);
                dispatch(cmd, gatherStress_, n);
                copyOver(cmd, &stressOf_, stress_, VkDeviceSize(n + 1) * kStressBytes);
            }
            break;
        }
        case Pass::Drift:
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &fellSet_, 0, nullptr);
            dispatch(cmd, cfg_.holes ? kickdriftHoles_ : kickdrift_, n, push);
            vk::computeBarrier(cmd);
            if (cfg_.holes) recordHolePass(cmd, true);
            break;
        case Pass::Tree:
            dispatch(cmd, leaf_, cfg_.level[0].y);
            vk::computeBarrier(cmd);
            for (uint32_t l = 1; l < cfg_.levels; ++l) {
                push.first = l;
                dispatch(cmd, upward_, cfg_.level[l].y, push);
                vk::computeBarrier(cmd);
            }
            break;
        case Pass::Groups:
            push.first = s.first >> GROUP_SHIFT;
            push.count = (s.count + 63) >> GROUP_SHIFT;
            dispatch(cmd, galaxies ? galaxy_.groups : groups_, push.count, push);
            if (last) vk::computeBarrier(cmd);
            break;
        case Pass::Leaves:
            push.first = s.first >> LEAF_SHIFT;
            push.count = (s.count + TREE_ARITY - 1) >> LEAF_SHIFT;
            dispatch(cmd, galaxies ? galaxy_.leaves : leaves_, push.count, push);
            if (last) vk::computeBarrier(cmd);
            break;
        case Pass::Lists:
            if (s.first == 0) {  // nobody queues yet
                vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                vkCmdFillBuffer(cmd, listHead_.handle, VkDeviceSize(2 * n + cfg_.walkerRoom) * 8, 16, 0);
                vk::barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
            }
            dispatch(cmd, lists_, s.count, push);
            if (last) vk::computeBarrier(cmd);
            break;
        case Pass::Fit: {  // over places in the queue, not over particles: see waits() in sim_common.glsl
            const uint32_t groups = (cfg_.listed + 63) / 64, all = std::bit_ceil(std::max(groups, 2u));
            auto place = [&](uint32_t i) { return uint32_t(uint64_t((i + 63) / 64) * all / groups) * 64; };
            push.first = place(s.first);
            push.count = place(s.first + s.count) - push.first;
            push.b = 32 - std::countr_zero(all);
            dispatch(cmd, fit_, push.count, push);
            vk::computeBarrier(cmd);
            push.a = 1;
            dispatch(cmd, lists_, push.count, push);
            if (last) vk::computeBarrier(cmd);
            break;
        }
        case Pass::Search:
        case Pass::Density:
            push.a = s.pass == Pass::Search;
            push.b = push.a || s.flag;
            if (settings_.small) push.v0.x = rockStrength({units::kSmallLength}).shearModulus;
            dispatch(cmd, galaxies ? galaxy_.density : settings_.stars ? densityGas_ : settings_.measuredRock ? densityRock_ : density_, last && s.pass == Pass::Density ? withWalkers(s.count) : s.count, push);
            if (last) vk::computeBarrier(cmd);
            break;
        case Pass::Reach:
            for (uint32_t l = 0; l < cfg_.levels; ++l) {
                push.first = l;
                dispatch(cmd, hmax_, cfg_.level[l].y, push);
                vk::computeBarrier(cmd);
            }
            break;
        case Pass::Gravity:
            push.v2 = spinOf(settings_.target);
            push.v3 = spinOf(settings_.impactor);
            dispatch(cmd, galaxies ? galaxy_.gravity : gravity_, s.count, push);
            if (last) vk::computeBarrier(cmd);
            break;
        case Pass::Hydro:
            push.a = 0;
            push.b = s.flag;
            if (shockEngine_) {
                if (s.first == 0) copyOver(cmd, strainKnown_ ? &strain_ : nullptr, strainOf_, VkDeviceSize(n) * 16);
                strainKnown_ = true;
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &strainSet_, 0, nullptr);
            }
            if (settings_.small) {
                const RockStrength r = rockStrength({units::kSmallLength});
                push.v0 = {r.shearModulus, r.strongest, r.frictionWhole, r.frictionBroken};
                push.v1 = {r.softens, r.breaksLater, r.breaksLaterFrom, 0};
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &stressSet_, 0, nullptr);
                if (s.first == 0) {
                    if (!stressKnown_) copyOver(cmd, nullptr, stress_, 0);
                    copyOver(cmd, &stress_, stressOf_, VkDeviceSize(n + 1) * 16);
                    if (stressTaken_) {
                        SimPush show = push;
                        show.count = n;
                        show.b = 2;
                        dispatch(cmd, hydroStrength_, withWalkers(n), show);
                        copyOver(cmd, &stress_, stressOf_, VkDeviceSize(n + 1) * 16);
                    }
                }
                stressKnown_ = true;
                stressTaken_ = false;
            }
            dispatch(cmd, settings_.small ? hydroStrength_ : shockEngine_ ? hydroShock_ : hydro_, last ? withWalkers(s.count) : s.count, push);
            if (last) vk::computeBarrier(cmd);
            break;
        case Pass::Kick:
            dispatch(cmd, galaxies ? galaxy_.kick : settings_.stars ? kickGas_ : settings_.measuredRock ? kickRock_ : kick_, n, push);
            vk::computeBarrier(cmd);
            if (cfg_.holes) recordHolePass(cmd, false);
            break;
        case Pass::Clock:
            push.first = 0;
            dispatch(cmd, advance_, 1, push);
            vk::computeBarrier(cmd);
            break;
        case Pass::Finish: {
            // Sums of 64 particles, then of 64 sums; `advance` folds the remainder.
            const VkPipeline diag = galaxies ? galaxy_.diag : settings_.stars ? diagGas_ : settings_.measuredRock ? diagRock_ : diag_;
            const uint32_t partials = (n + 63) / 64;
            SimPush d;
            d.first = 0;
            d.count = 0;
            dispatch(cmd, diag, partials, d);
            vk::computeBarrier(cmd);
            d.first = 1;
            d.a = partials;
            d.b = 0;
            d.count = partials * 6;
            const uint32_t tops = (partials + 63) / 64;
            dispatch(cmd, diag, tops, d);
            vk::computeBarrier(cmd);
            SimPush adv;
            adv.first = 1;
            adv.a = tops;
            adv.b = partials * 6;
            adv.count = shockEngine_ ? ENGINE_SHOCK : ENGINE_USUAL;
            if (plan_[0].pass == Pass::Flight) adv.v0.x = float(legs_[cycles_].time - legs_[cycles_ - 1].time);
            dispatch(cmd, advance_, 1, adv);
            vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                        VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
            if (!settings_.small) {  // nothing there is hit faster than sound, and the room for it says how broken rock is
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &frontSet_, 0, nullptr);
                dispatch(cmd, galaxies ? galaxy_.shine : front_, n);
                vk::computeBarrier(cmd);
            }
            recordDueSnapshot(cmd);
            break;
        }
        case Pass::Flight: {
            const FlightPoint &from = legs_[cycles_ - 1], &to = legs_[cycles_];
            const float time = float(to.time - from.time);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 1, 1, &stressSet_, 0, nullptr);
            for (uint32_t k = 0; k < 2; ++k) {
                const double angle = double(k ? settings_.impactor.rate : settings_.target.rate) * time;
                push.b = k;
                push.v0 = {from.pos[k].x, from.pos[k].y, from.pos[k].z, float(std::cos(angle))};
                push.v1 = {from.vel[k].x, from.vel[k].y, from.vel[k].z, float(std::sin(angle))};
                push.v2 = {to.pos[k].x, to.pos[k].y, to.pos[k].z, 0};
                push.v3 = {to.vel[k].x, to.vel[k].y, to.vel[k].z, 0};
                dispatch(cmd, flight_, n, push);  // each writes its own particles, but asks every one whose it is
                vk::computeBarrier(cmd);
            }
            stressTaken_ = stressKnown_;  // it has turned along, and neighbors have yet to see it
            const bool lands = plan_.size() > 1;  // then the rest of the cycle finishes it
            SimPush clock;
            clock.first = lands ? 3 : 2;
            clock.v0 = {time, to.fastest, 0, 0};
            dispatch(cmd, advance_, 1, clock);
            vk::barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                        VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
            if (!lands) recordDueSnapshot(cmd);
            break;
        }
        case Pass::Count: break;
    }
}

bool GpuSim::recordCycle(VkCommandBuffer cmd, const Admit& admit, const Mark& mark) {
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &set_, 0, nullptr);
    while (cursor_ < plan_.size()) {
        Slice s = plan_[cursor_];  // what is left of the pass
        s.first = offset_;
        s.count -= offset_;
        if (admit) {
            const uint32_t fits = admit(s);
            if (fits < s.count) s.count = divisible(s.pass) ? fits / kGrain * kGrain : 0;
            if (!s.count) {
                vk::computeBarrier(cmd);  // the next submission may continue with a dependent pass
                return false;
            }
        }
        if (cursor_ == 0 && offset_ == 0) {  // one engine for all of a cycle
            shockEngine_ = settings_.shockEngine && !settings_.small && !settings_.stars && !settings_.galaxies.gas;
            if (!shockEngine_) strainKnown_ = false;
        }
        recordSlice(cmd, s);
        if (mark) mark(s);
        offset_ += s.count;
        if (offset_ < plan_[cursor_].count) continue;
        ++cursor_;
        offset_ = 0;
    }
    return true;
}

void GpuSim::recordHandover(VkCommandBuffer cmd) {
    recordPath(cmd, cycles_ == 0);
    ++cycles_;
    planCycle();
}

void GpuSim::recordFullCycle(VkCommandBuffer cmd) {
    recordCycle(cmd);
    recordHandover(cmd);
}

}  // namespace theia

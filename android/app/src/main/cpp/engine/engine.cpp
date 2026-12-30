#include "engine/engine.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <utility>

#include "core/crust.h"
#include "core/log.h"
#include "core/palette.h"
#include "core/snapshot.h"
#include "core/units.h"
#include "engine/galaxy_look.h"
#include "engine/night.h"

namespace theia {
namespace {

constexpr double kPace = 0.2 * 3600.0 / units::kTimeS;  // 1x: 0.2 simulated hours per second, in code time
constexpr double kFirstInterval = 0.1;    // code time between snapshots until the recorder thins them
constexpr double kEditPause = 0.25;       // seconds without edits before the bodies settle again
constexpr double kPressTime = 0.3;        // seconds: a finger that rests on a body for longer means it, tap or not
constexpr double kPublishEvery = 0.1;
// Physics in the background is handed over in portions this long. Phones let apps take turns on the GPU
// between portions, so a long one would make whatever is on the screen stutter.
constexpr double kBackgroundMs = 10;
constexpr size_t kReplayAhead = 4;         // recorded moments
constexpr double kTooHotRest = 1.0;        // seconds between looks at the temperature
// Small worlds fly to their crash as fast as the user wants, but not faster than can be watched: in seconds, how long all of
// the way takes at least, and how soon it gets slower toward its end, until it is at the pace of the crash.
constexpr double kCoastTakes = 2.5, kCoastBrakes = 1.0;
constexpr double kClockNews = 5.0;         // per second, how fast the shown time takes in measured cycle lengths
constexpr int kMeasureCycles = 2;         // settling cycles, and seconds, before their cost is trusted
constexpr double kMeasureAfter = 1.5;
constexpr double kPhysicsShare = 0.65;    // of the GPU's time while a run is on, for the automatic particle count
constexpr double kReserve = 1.5;          // a phone gets slower as it warms up, and faster settings need room too
constexpr double kImpactStep = 0.7;       // steps during an impact are this much shorter than before it
constexpr uint32_t kTiers[] = {10000, 20000, 50000, 100000, 150000, 200000, 250000};
constexpr float kFar = 600.0f;
// Scenes reach further than the crash of two planets: how far the camera may go there, how much room it leaves around the
// matter, from how many star radii on it shows all of a black hole and from how many times as far on it begins to, how much
// too wide a picture has to be to wait for what grows, as a power of e, and by how much code time a picture can be later than
// the one before without being another moment.
constexpr double kMostDistance = 20000.0, kRoom = 1.35, kRoomOfGalaxies = 0.85, kClose = 18.0, kComing = 3.0, kWaits = 0.5, kJump = 0.5;
// Where all bodies are watched: room around them, and in sizes of the scene at its start, how far from the main one a body
// stays in the picture and how close that gets at most.
constexpr double kMargin = 1.06, kStays = 1.6, kNever = 0.2;
// Galaxies: how near the camera gets to a place in one, how many suns a year are born where the solver counts one mass per time.
constexpr double kLeastInGalaxy = 0.2, kSunsAYear = 158750;
constexpr uint32_t kUsualInGalaxies = 100000;  // what is measured on planets says little about them, and arms want many
// Steps get short ahead of a touch: how much code time ahead it is looked for, and how close that is, in distances at which
// round bodies would touch.
constexpr double kLookAhead = 3.0, kTouchRoom = 1.15;
constexpr float kBloom = 0.12f;
constexpr float kCoreShine = 0.92f;  // share of the iron core seen through a thin layer of rock
constexpr float kVaporDense = 900.0f, kVaporDust = 0.03f;  // how much of the light a cloud stops, see render_types.h
constexpr double kBlastLife = 1.8;        // code time that a blast stays visible
constexpr double kTumble = 0.064, kTumbleMost = 0.0128;  // of what loose rocks turn in all, in an hour of the crash and at most in a second
constexpr float kRaft = 0.17f;             // Earth radii across a raft of crust on a sea of lava
constexpr float kRaftGround = 2.4f;        // squares of Earth's radius that SEA_RAFTS of them cover, with some to spare
constexpr double kRest = 0.25;            // seconds without a movement until the picture gets every pixel
constexpr double kDotShare = 0.85;        // of the time of a picture that goes by its dots
constexpr double kBlastSpeed = 1.5, kBlastBegins = 0.12;  // code units
constexpr double kDazzled = 0.35;         // code time after a blast in which the eye gets used to the dark again
constexpr double kTouch = 0.02;           // code time from the first contact until it is felt
constexpr double kGasDims = 0.034;        // m^2/kg, of light by the electrons of a star's gas
constexpr double kGasDense = 3.0;         // optical depth of a particle at the mean density of its star, as it is drawn
constexpr double kTouching = 1.0;         // code time after two bodies of a scene were close that their crash can last
constexpr double kBlastLead = 0.15, kBlastTail = 1.0;  // code time around a blast that stays recorded as finely as it was
constexpr float kPullVelocity = 0.4f;     // code velocity per Earth radius of pull
constexpr float kMaxLaunchSpeed = 4.0f, kMaxLaunchDistance = 14.0f;

std::vector<gpu::Hole> holesOf(const Staging& staging) {
    std::vector<gpu::Hole> out;
    for (const BodyState* b : staging.points()) {
        gpu::Hole h{float(b->pos.x), float(b->pos.y), float(b->pos.z), float(b->mass), float(b->vel.x), float(b->vel.y), float(b->vel.z)};
        h.horizon = b->type == BodyType::Hole ? float(b->radius) : 0.0f;
        h.reach = float(b->reach);
        out.push_back(h);
    }
    return out;
}

SimSettings settingsFor(const Staging& staging) {
    const ImpactParams& p = staging.params;
    SimSettings s;
    s.target = {toFloat(staging.target.pos), float(staging.target.spin)};
    s.impactor = {toFloat(staging.impactor.pos), float(staging.impactor.spin)};
    s.particles = p.particleCount;
    s.totalMass = staging.mass;
    s.small = p.small();
    s.stars = p.stars();
    s.holes = holesOf(staging);
    s.coolingBoost = p.coolingBoost;
    s.shockEngine = p.shockEngine;
    s.measuredRock = p.measured();
    if (p.galaxies()) s.galaxies = {staging.split.gas, staging.split.starsEnd, staging.split.mass, kGalaxySoftness, kDarkSoftness};
    s.snapshotInterval = kFirstInterval;
    return s;
}

double clockOf(const gpu::SimState& s) { return double(s.timeHi) + s.timeLo; }
double totalEnergy(const gpu::SimState& s) {
    double sum = double(s.kinetic) + s.internal + s.potential + s.radiated + s.radiatedLo;
    for (const gpu::Hole& h : s.hole) sum += h.heat;
    return sum;
}
Vec3d angularMomentum(const gpu::SimState& s) { return {s.angX, s.angY, s.angZ}; }
double dissipated(const gpu::SimState& s) { return double(s.dissipated) + s.dissipatedLo; }

Outcome inEarths(Outcome o, const units::Unit& u) {
    for (double* length : {&o.planetRadius, &o.rocheLimit, &o.escapeSpeed, &o.extent}) *length *= u.length;
    for (double* mass : {&o.planetMass, &o.diskMassLunar, &o.moonSeedMassLunar}) *mass *= u.mass();
    return o;
}
Clump inEarths(Clump c, const units::Unit& u) {
    c.mass *= u.mass();
    c.pos = c.pos * u.length;
    c.vel = c.vel * u.length;
    for (double* length : {&c.radius, &c.distance, &c.orbit.semiMajor, &c.orbit.periapsis, &c.orbit.apoapsis}) *length *= u.length;
    c.orbit.energy *= u.energy();
    return c;
}

// What a body has at its fastest when it falls past a black hole, at least where that would tear it. All in all that is next
// to nothing, for the hole pulls it in as deep. But it is what a step can get wrong.
double energyAtPlay(const Staging& s) {
    double most = 0;
    for (const BodyState& hole : s.bodies)
        if (hole.type == BodyType::Hole)
            for (const BodyState* b : s.solid()) most = std::max(most, b->mass * hole.mass / std::max(hole.reach, b->radius * std::cbrt(hole.mass / b->mass)));
    const Meeting& m = s.forecast.first;
    if (m.a < 0) return most;
    const BodyState &a = s.bodies[size_t(m.a)], &b = s.bodies[size_t(m.b)];
    if (a.type != BodyType::Hole && b.type != BodyType::Hole) return most;
    return std::max(most, 0.5 * a.mass * b.mass / (a.mass + b.mass) * m.speed * m.speed);
}

// What a run is measured against: the angular momentum that there is to get wrong, and about what a usual impact of its
// bodies peaks at, in heat per time.
struct Measure { double spin, power; };
Measure measureOf(const Staging& s) {
    const Meeting& first = s.forecast.first;
    // A planet beside stars gives next to nothing to what it hits.
    const bool mixed = s.params.scene(), meets = !mixed || (first.a >= 0 && !s.bodies[size_t(first.a)].point && !s.bodies[size_t(first.b)].point);
    const BodyState &a = mixed && meets ? s.bodies[size_t(first.a)] : s.target, &b = mixed && meets ? s.bodies[size_t(first.b)] : s.impactor;
    double mass, speed, way;
    if (meets && a.type != BodyType::Hole && b.type != BodyType::Hole) {
        mass = a.mass * b.mass / (a.mass + b.mass);
        speed = s.approach.hits ? s.approach.impactSpeed : s.escapeSpeed;
        way = s.contactDistance;
    } else {  // nobody hits it, so it is measured against its own pull
        const BodyState& alone = a.type != BodyType::Hole ? a : b.type != BodyType::Hole ? b : s.target;
        mass = alone.mass;
        speed = std::sqrt(2 * alone.mass / alone.radius);
        way = alone.radius;
    }
    // Drift of a nearly head-on run is measured against what a grazing one would carry.
    // Spins against the orbit take away from the sum, not from what there is to get wrong.
    double spin = std::abs(s.target.angularMomentum) + std::abs(s.impactor.angularMomentum);
    if (mixed) {
        double all = 0;
        for (const BodyState& x : s.bodies) all += x.mass;
        for (const BodyState& x : s.bodies) spin += x.mass * std::max(length(cross(x.pos, x.vel)), 0.1 * std::sqrt(2 * all * length(x.pos)));
    } else
        spin += length(cross(b.pos - a.pos, b.vel - a.vel)) * mass;
    return {std::max(0.1 * mass * way * speed, spin), 0.1 * mass * speed * speed * speed / way};
}

Vec3f limited(const Vec3f& v, float most) {
    const float l = length(v);
    return l > most ? v * (most / l) : v;
}
double ease(double rate, double dt) { return 1.0 - std::exp(-rate * dt); }

// Two sets of swirls for the cloud of vapor, half a life apart, see FrameUniforms. The older the crash, the longer a set
// lasts, because everything in it moves slower and slower.
void swirls(double time, gpu::VEC4 (&out)[2]) {
    constexpr double kBegins = 0.5, kShare = 0.35, kLongest = 5.0, kFine = 0.45;  // code time, of the age, code time, per Earth radius
    constexpr double kEven = kLongest / kShare - kBegins;                         // from then on all last equally long
    const double evenAt = std::log(kEven / kBegins + 1) / kShare;
    const double t = std::max(time, 0.0);
    const double lives = t < kEven ? std::log(t / kBegins + 1) / kShare : evenAt + (t - kEven) / kLongest;
    for (int j = 0; j < 2; ++j) {
        const double at = lives + 0.5 * j, set = std::floor(at), age = at - set, born = set - 0.5 * j;
        const double since = born < evenAt ? kBegins * (std::exp(std::max(born, 0.0) * kShare) - 1) : kEven + (born - evenAt) * kLongest;
        out[j] = {float((age + 0.35) * std::min((t + kBegins) * kShare, kLongest)), float(1 - std::abs(2 * age - 1)),
                  float(kFine * (1 + 2 * std::exp(-since / 3.0))), float(std::fmod(set * 0.618 + 0.31 * j, 1.0))};
    }
}

void beginOnce(VkCommandBuffer cmd) {
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
}
double secondsSince(std::chrono::steady_clock::time_point then) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - then).count();
}
double appSeconds() { return secondsSince({}); }

}  // namespace

Engine::Engine(const Options& options) : options_(options) { params_.particleCount = 0; }

bool Engine::init(const std::vector<const char*>& extensions, bool presentable) {
    if (!device_.init(extensions, presentable, options_.validation, options_.pipelineFile)) return false;
    const auto began = std::chrono::steady_clock::now();
    try {
        sortPipelines_ = std::make_unique<RadixSortPipelines>(device_);
        sim_ = std::make_unique<GpuSim>(device_, *sortPipelines_);
        THEIA_LOGI("Shaders of the physics ready after %.2f s", secondsSince(began));
        // Not when the window comes: it can take seconds, and whoever takes a window away waits for what is going on.
        if (presentable) ensureRenderer(vk::kWindowFormat);
    } catch (const vk::Refused&) {
        return false;
    }
    for (Slot& s : slots_) {
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.queueFamilyIndex = device_.queueFamily();
        vkCreateCommandPool(device_.handle(), &pi, nullptr, &s.pool);
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = s.pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        vkAllocateCommandBuffers(device_.handle(), &ai, &s.solve);
        vkAllocateCommandBuffers(device_.handle(), &ai, &s.draw);
        const VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        vkCreateFence(device_.handle(), &fi, nullptr, &s.fence);
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = kStamps;
        vkCreateQueryPool(device_.handle(), &qi, nullptr, &s.queries);
        s.state = device_.createBuffer(sizeof(gpu::SimState), VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Readback);
        s.marks.reserve(kMaxMarks);
    }
    if (options_.autoParticles) {
        autoParticles_ = options_.autoParticles;
        autoMeasured_ = true;
    }
    if (!device_.hasTimestamps()) {
        passMeasured_ = true;
    }
    return true;
}

Engine::~Engine() {
    if (!device_.handle()) return;
    device_.waitIdle();
    swapchain_.reset();
    renderer_.reset();
    device_.destroy(offscreen_);
    for (Slot& s : slots_) {
        device_.destroy(s.state);
        device_.destroy(s.staging);
        vkDestroyQueryPool(device_.handle(), s.queries, nullptr);
        vkDestroyFence(device_.handle(), s.fence, nullptr);
        vkDestroyCommandPool(device_.handle(), s.pool, nullptr);
    }
}

uint64_t Engine::post(std::function<void(Engine&)> command) {
    uint64_t number;
    {
        std::lock_guard lock(commandMutex_);
        commands_.push_back(std::move(command));
        number = ++posted_;
    }
    if (wake_) wake_();
    return number;
}

void Engine::runCommands() {
    std::vector<std::function<void(Engine&)>> batch;
    {
        std::lock_guard lock(commandMutex_);
        batch.swap(commands_);
    }
    for (auto& c : batch) {
        c(*this);
        ++heard_;
    }
    if (!batch.empty()) touch();
}

Published Engine::published() const {
    std::lock_guard lock(publishMutex_);
    return published_;
}

FrameClock Engine::frameClock() const {
    std::lock_guard lock(publishMutex_);
    return publishedClock_;
}

// --- Output ---------------------------------------------------------------------------------------

void Engine::ensureRenderer(VkFormat format) {
    if (renderer_ && format == format_) return;
    drain();
    format_ = format;
    renderer_.reset();
    const auto began = std::chrono::steady_clock::now();
    renderer_ = std::make_unique<Renderer>(device_, *sortPipelines_, format, labelFont());
    THEIA_LOGI("Shaders of the picture ready after %.2f s", secondsSince(began));
    device_.keepPipelines();
    if (sim_->particles()) {
        renderer_->bindSim(*sim_);
        if (materials_.size() == sim_->particles()) renderer_->setMaterials(materials_, measuredRock());
    }
    for (Slot& s : slots_) s.snapA = s.snapB = s.membership = s.crust = 0;
}

bool Engine::attachSurface(VkSurfaceKHR surface, uint32_t width, uint32_t height, float pxPerDp) {
    detachSurface();
    swapchain_ = std::make_unique<vk::Swapchain>(device_, surface);
    try {
        ensureRenderer(swapchain_->format());
    } catch (const vk::Refused&) {
        swapchain_.reset();
        return false;
    }
    resize(width, height, pxPerDp);
    return true;
}

void Engine::detachSurface() {
    if (!swapchain_) return;
    drain();
    swapchain_.reset();
}

void Engine::resize(uint32_t width, uint32_t height, float pxPerDp) {
    width_ = width;
    height_ = height;
    pxPerDp_ = pxPerDp;
    reconfigure_ = true;
    touch();
}

void Engine::attachOffscreen(uint32_t width, uint32_t height, float pxPerDp) {
    drain();
    device_.destroy(offscreen_);
    offscreen_ = device_.createImage(width, height, VK_FORMAT_R8G8B8A8_UNORM,
                                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    ensureRenderer(VK_FORMAT_R8G8B8A8_UNORM);
    resize(width, height, pxPerDp);
}

std::vector<uint8_t> Engine::readPixels() {
    drain();
    std::vector<uint8_t> out(size_t(offscreen_.width) * offscreen_.height * 4);
    vk::Buffer b = device_.createBuffer(out.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT, vk::Memory::Readback);
    device_.immediate([&](VkCommandBuffer cmd) {
        VkBufferImageCopy k{};
        k.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        k.imageExtent = {offscreen_.width, offscreen_.height, 1};
        vkCmdCopyImageToBuffer(cmd, offscreen_.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b.handle, 1, &k);
    });
    device_.invalidate(b);
    std::memcpy(out.data(), b.map, out.size());
    device_.destroy(b);
    return out;
}

// Sizes everything that depends on the output or on the governor's render scale. False when the window gives nothing to
// draw into: what is left from before has another size.
bool Engine::prepareTargets() {
    const Governor::Plan& plan = governor_.plan();
    const float fixed = options_.renderScale;
    const bool stars = builder_.staging().params.stars(), galaxies = sim_->settings().galaxies.gas > 0;
    // A star of a galaxy is a point: each gets every dot of the display, and dots cost next to nothing there.
    const float scale = galaxies ? 1.0f : fixed > 0 ? fixed : plan.still ? 1.0f : plan.renderScale;
    const float glow = galaxies ? 1.0f : options_.glowScale > 0 ? options_.glowScale : fixed > 0 ? fixed : plan.still ? 1.0f : plan.glowScale;
    const bool liquid = liquidSkin_ && softness_ < 1.0f && !galaxies;  // at full softness there are no balls left to close
    // Should the GPU ever lose a planet's surface, a planet of balls beats one full of holes. The notes say so.
    // Nor do stars have one.
    const bool worlds = worlds_ && renderer_->surfaces().good() && !stars && !galaxies;
    if (!reconfigure_ && scale == scale_ && glow == glowScale_ && liquid == skinReady_ && worlds == tiled_ && stars == starry_ && galaxies == galactic_)
        return true;
    drain();
    if (device_.lost()) return false;
    if (reconfigure_ && swapchain_) {
        if (!swapchain_->configure(width_, height_)) return false;
        width_ = swapchain_->width();
        height_ = swapchain_->height();
    }
    reconfigure_ = false;
    scale_ = scale;
    glowScale_ = glow;
    skinReady_ = liquid;
    tiled_ = worlds;
    starry_ = stars;
    galactic_ = galaxies;
    renderer_->resize(width_, height_, scale, glow, liquid, worlds, stars, galaxies);
    camera_.setViewport(float(width_), float(height_));
    return true;
}

// --- Frame ----------------------------------------------------------------------------------------

bool Engine::frame(double now, std::span<const Refresh> offers) {
    // After a rest the real gap would look like a hitch in every animation.
    double dt = asleep_ ? 1.0 / 60.0 : std::clamp(now - lastFrame_, 0.0, 0.1);
    lastFrame_ = now_ = now;
    const uint32_t index = uint32_t(frame_ % kFrameSlots);
    Slot& s = slots_[index];
    if (s.pending) collect(s);
    takeAnalysis();
    runCommands();
    if (device_.lost()) return giveUp();
    if (background_ && mode_ == RunMode::Running && shownTime() >= backgroundEnd_) {
        THEIA_LOGI("Out of sight the run pauses at %.2f h", units::hours(liveTime_));
        mode_ = RunMode::Paused;
    }
    if (!renderer_ || hidden()) {
        loseAim();
        const bool more = renderer_ && workHidden(s, dt);
        if (device_.lost()) return giveUp();
        asleep_ = !more;
        if (asleep_ || now - lastPublish_ >= kPublishEvery) publish();
        return more;
    }
    if (wasHidden_) {  // the world has moved on: no sliding there from where it was left
        wasHidden_ = false;
        cameraReady_ = false;
    }

    const bool stars = builder_.staging().params.stars();
    const bool boils = stars && turning() && !moving();  // and nothing else goes on
    const bool stirs = (animating() && !boils) || shownTime() != restTime_ || softness_ != restSoftness_;
    const bool simulating = !held() && (mode_ == RunMode::Running || (mode_ == RunMode::Staged && settleLeft_ > 0));
    // What moves goes by the time between the refreshes of two pictures, not by the time between their begins. Not where the
    // window does not take the time that a picture is meant for: then each appears as soon as it can.
    double showAt = 0;
    if ((simulating || playing_) && !offers.empty() && swapchain_ && device_.canTimePictures()) {
        showAt = aim(s, now, offers);
        if (moments_.gap() > 0) dt = std::min(moments_.gap(), 0.25);  // the slowest pictures come every 0.2 s
    } else {
        loseAim();
    }
    rested_ = stirs ? 0 : rested_ + dt;
    Governor::Input gov;
    gov.dt = dt;
    gov.drawMs = drawMs_;
    gov.stillMs = stillMs_;
    gov.drawShare = kDotShare;
    gov.glow = glow();
    gov.stars = stars;
    gov.every = fullSharpness_ || galactic_;  // stars of a galaxy are points: a coarser picture would lose them
    gov.simulating = simulating;
    gov.displayHz = moving() ? displayHz_ : std::min(displayHz_, 60.0f);  // calm turning needs no more
    if (offers.size() > 1) gov.refreshHz = float(double(offers.size() - 1) / (offers.back().at - offers.front().at));
    gov.rests = rested_ > kRest;
    gov.boils = boils;
    gov.thermalStatus = thermalStatus_;
    gov.share = share_;
    gov.behind = pacer_.behind();
    gov.hand = grabbing_;
    gov.stir = stir(dt);
    governor_.update(gov);
    const double turned = kTumble * units::hours(shownTime() - restTime_), most = kTumbleMost * dt;
    tumble_ += std::clamp(turned, -most, most);
    tumble_ -= std::floor(tumble_);
    // While things move names stay where they are for as long as that is good enough. Afterwards they go where they fit best.
    const bool calm = camera_.settled() && !grabbing_ && !stageDirty_ && !playing_ && mode_ != RunMode::Running && analyzer_.idle() &&
                      shownTime() == restTime_;
    calm_ = calm ? calm_ + dt : 0;
    untidy_ |= !calm;
    restTime_ = shownTime();
    restSoftness_ = softness_;
    prepareSolver();  // first, so that the picture is made for the scene that it is going to show
    const bool ready = prepareTargets();
    if (const uint32_t seed = uint32_t(builder_.staging().params.seed); ready && worlds_ && !params_.stars() && !params_.galaxies() && renderer_->wantsWorlds(seed)) {
        drain();
        renderer_->makeWorlds(seed);
    }
    advanceReplay(dt);

    std::optional<vk::Swapchain::Frame> output;
    if (!ready || (swapchain_ && !(output = swapchain_->acquire(index)))) {
        loseAim();
        reconfigure_ = true;
        asleep_ = false;
        return true;
    }

    // Physics takes a little longer or shorter in every frame. For pictures that still come evenly, each goes to the GPU
    // ahead of the physics and has its own moment to appear: a display that refreshes twice for each picture would show it
    // a refresh early or late otherwise. Only new or moved planets have to get there before their picture. They are handed
    // over one by one because a phone's driver holds back all of what comes at once until the window has an image for it.
    if (turning()) {  // at the pace they will have in the run
        const Staging& planets = builder_.staging();
        if (camera_.flight() <= 0) turned_[0] = std::remainder(turned_[0] + planets.target.spin * kPace * dt, 2 * kPi);
        turned_[1] = std::remainder(turned_[1] + planets.impactor.spin * kPace * dt, 2 * kPi);
        boiled_ += kPace * dt;
    }
    s.drawn = true;
    s.still = governor_.plan().still;
    s.drawnLast = work_ != Work::None || launchNow_;
    const vk::Swapchain::Frame* window = output ? &*output : nullptr;
    vkResetCommandPool(device_.handle(), s.pool, 0);
    s.pending = s.drawnLast ? submitSolver(s, dt, VK_NULL_HANDLE) && submitPicture(s, index, dt, window, showAt, s.fence)
                            : submitPicture(s, index, dt, window, showAt, VK_NULL_HANDLE) && submitSolver(s, dt, s.fence);
    if (!s.pending) return giveUp();
    ++frame_;

    // Achieved pace, over half-second windows.
    ++windowFrames_;
    if (windowStart_ < 0 || asleep_) {
        windowStart_ = now;
        windowTime_ = shownTime();
        windowSteps_ = totalSteps_;
        windowFrames_ = 0;
    } else if (now - windowStart_ > 0.5) {
        const double span = now - windowStart_;
        fps_ = double(windowFrames_) / span;
        stepRate_ = double(totalSteps_ - windowSteps_) / span;
        rate_ = mode_ == RunMode::Running || playing_ ? std::max(0.0, std::abs(units::hours(shownTime() - windowTime_)) / span) : 0.0;
        windowStart_ = now;
        windowTime_ = shownTime();
        windowSteps_ = totalSteps_;
        windowFrames_ = 0;
    }

    hurry_ += (rate_ / units::hours(1.0) / GRAIN_LIFE - hurry_) * std::min(dt / 0.3, 1.0);

    const bool sharper = !governor_.plan().still && std::min(scale_, glowScale_) < 1 && options_.renderScale <= 0;  // is still to come
    if (animating() || sharper || (calm && untidy_)) touch();
    else --drawFrames_;
    asleep_ = drawFrames_ <= 0;
    feelBlasts();
    clockNow_.hours = units::hours(shownTime());
    clockNow_.endHours = units::hours(recorder_.endTime());
    clockNow_.force = shownForce();
    {
        std::lock_guard lock(publishMutex_);
        publishedClock_ = clockNow_;
    }
    if (asleep_ || now - lastPublish_ >= kPublishEvery) publish();
    return !asleep_;
}

bool Engine::submitPicture(Slot& s, uint32_t index, double dt, const vk::Swapchain::Frame* output, double showAt, VkFence done) {
    beginOnce(s.draw);
    vkCmdResetQueryPool(s.draw, s.queries, kPictureStamp, 1 + Renderer::kParts);
    vkCmdWriteTimestamp2(s.draw, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, s.queries, kPictureStamp);
    updateScene(dt);
    updateCamera(dt);
    const CameraMatrices view = camera_.matrices();
    const bool replaying = mode_ == RunMode::Replay;
    if (replaying) {
        loadReplayFrame(s, index);
    } else if (s.membership != membershipVersion_) {
        uint8_t* out = renderer_->inputs(index).clumpOf;
        if (membership_.empty()) std::memset(out, 0, sim_->particles());
        else std::memcpy(out, membership_.data(), membership_.size());
        s.membership = membershipVersion_;
    }
    if (s.crust != crustVersion_ && !crust_.empty()) {
        const Renderer::SlotInputs in = renderer_->inputs(index);
        std::ranges::copy(crust_, in.crust);
        std::ranges::copy(homes_, in.homes);  // stars have none, nor a net
        std::ranges::copy(net_.knots, in.knots);
        std::ranges::copy(net_.corners, in.corners);
        s.crust = crustVersion_;
    }
    fillUniforms(index, view);
    s.probed = camera_.grounded() && !galactic_ ? landing_ : 0;  // among stars there is no rock to look for
    const Renderer::Counts counts = paintOverlays(index, view, dt);
    renderer_->recordPrepare(s.draw, index, replaying ? Renderer::Source::Replay : Renderer::Source::Live);
    RenderTargetInfo target;
    target.width = width_;
    target.height = height_;
    if (output) {
        target.image = output->image;
        target.view = output->view;
    } else {
        target.image = offscreen_.handle;
        target.view = offscreen_.view;
        target.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    }
    renderer_->recordDraw(s.draw, index, target, counts, s.queries, kPictureStamp + 1);
    vkEndCommandBuffer(s.draw);
    if (!s.drawnLast) s.handed = appSeconds();
    if (s.timed) handing_ += (s.handed - aimedAt_ - handing_) * 0.1;
    if (!submit(s.draw, output, done)) return false;
    // Half a refresh of the fastest panel earlier is still after the refresh before.
    if (output && !swapchain_->present(*output, showAt > 0 ? int64_t((showAt - 0.004) * 1e9) : 0)) reconfigure_ = true;
    return true;
}

// When the GPU will be through with the frame before, by the app's clock, 0 = it is. The results of that one are not here
// yet, but those of the one before it are.
double Engine::through() const {
    const Slot& before = slots_[(frame_ + 1) % kFrameSlots];
    if (!before.pending || vkGetFenceStatus(device_.handle(), before.fence) == VK_SUCCESS) return 0;
    return std::max(through_, before.handed) + before.expectedMs * 1e-3;
}

// Picks the refresh of the display that the picture begun at `now` is meant for.
double Engine::aim(Slot& s, double now, std::span<const Refresh> offers) {
    aimedAt_ = appSeconds();
    const Slot& before = slots_[(frame_ + 1) % kFrameSlots];
    Moments::Picture p;
    p.begun = now;
    if (before.pending) p.before = std::max(through_, before.handed) + (before.drawnLast ? before.expectedMs : drawMs_) * 1e-3;
    p.ready = s.foreseen = std::max(through(), aimedAt_ + handing_) + drawMs_ * 1e-3;
    p.period = 1 / double(targetFps());
    p.images = int(swapchain_->images());
    p.hand = grabbing_;
    s.timed = true;
    const double gap = moments_.gap(), at = moments_.next(offers, p);
    otherGaps_ += gap > 0 && std::abs(moments_.gap() - gap) > 0.004;
    return at;
}

// Nobody knows when the next picture comes.
void Engine::loseAim() {
    moments_.reset();
    for (Slot& s : slots_) s.timed = false;
}

bool Engine::submitSolver(Slot& s, double dt, VkFence done) {
    if (s.drawnLast || !s.drawn) s.handed = appSeconds();
    beginOnce(s.solve);
    recordSolver(s.solve, s, dt);
    vkEndCommandBuffer(s.solve);
    return submit(s.solve, nullptr, done);
}

bool Engine::submit(VkCommandBuffer cmd, const vk::Swapchain::Frame* output, VkFence done) {
    VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    ci.commandBuffer = cmd;
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &ci;
    if (output) {
        wait.semaphore = output->acquired;
        wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        signal.semaphore = output->rendered;
        signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        si.waitSemaphoreInfoCount = si.signalSemaphoreInfoCount = 1;
        si.pWaitSemaphoreInfos = &wait;
        si.pSignalSemaphoreInfos = &signal;
    }
    return device_.done(vkQueueSubmit2(device_.queue(), 1, &si, done), "vkQueueSubmit2");
}

// Without the GPU there is nothing left to do but to say so. The recording is still there for capture().
bool Engine::giveUp() {
    pause();
    asleep_ = true;
    publish();
    return false;
}

// Physics without a picture, one portion per call. False when there is nothing left to do.
bool Engine::workHidden(Slot& s, double dt) {
    rest_ = 0;
    if (!background_ || held() || (mode_ != RunMode::Running && !launchPending_)) {
        drain();
        takeAnalysis();
        return false;
    }
    wasHidden_ = true;
    Governor::Input gov;  // only for the heat: nothing is drawn, so there is nothing to learn about drawing
    gov.dt = dt;
    gov.simulating = true;
    gov.displayHz = displayHz_;
    gov.thermalStatus = thermalStatus_;
    const Governor::Plan& plan = governor_.update(gov);
    if (plan.halt || plan.duty < 0.02f) {
        rest_ = kTooHotRest;
        return true;
    }
    const double busy = plan.duty * share_;
    rest_ = busy < 0.98 ? hiddenMs_ * 1e-3 / busy : 0.0;  // counted from here, while the GPU works
    prepareSolver();

    s.drawn = s.drawnLast = false;
    vkResetCommandPool(device_.handle(), s.pool, 0);
    s.pending = submitSolver(s, dt, s.fence);
    if (!s.pending) return false;
    ++frame_;
    easingRun_ = 0;
    clockNow_.hours = units::hours(shownTime());
    clockNow_.endHours = units::hours(recorder_.endTime());
    std::lock_guard lock(publishMutex_);
    publishedClock_ = clockNow_;
    return true;
}

void Engine::setBackground(bool on, double pauseEvery) {
    if (on && !background_) lostSight_ = !planetInSight();
    // What went on meanwhile may have pushed the planet out of a picture that stands still.
    if (!on && background_ && !lostSight_) newScene_ = true;
    background_ = on;
    // One that is as good as reached is left behind.
    backgroundEnd_ = pauseEvery > 0 ? units::fromHours((std::floor(units::hours(liveTime_) / pauseEvery + 0.01) + 1) * pauseEvery) : 1e30;
}

bool Engine::turning() const {
    const Staging& s = builder_.staging();
    return mode_ == RunMode::Staged && !held() && (s.params.stars() || s.impactor.spin != 0 || (s.target.spin != 0 && camera_.flight() <= 0));
}

bool Engine::moving() const {
    const bool working = mode_ == RunMode::Running || stageDirty_ || drifted_ || work_ != Work::None || launchPending_ ||
                         (mode_ == RunMode::Staged && settleLeft_ > 0);
    return (working && !held()) || playing_ || grabbing_ || reconfigure_ || !camera_.settled() ||
           !analyzer_.idle() || gridFade_ != float((overlays_ & OVERLAY_GRID) != 0) ||
           rocheFade_ != float((overlays_ & OVERLAY_ROCHE) != 0) || escapeFade_ != float((overlays_ & OVERLAY_ESCAPE) != 0) ||
           std::any_of(labelGlide_.begin(), labelGlide_.end(), [](const TagGlide& t) { return t.drawn && t.left > 0; });
}

// How fast the picture changes, in dots per second. As fast as can be where that is not known.
double Engine::stir(double dt) {
    constexpr double kAll = std::numeric_limits<double>::infinity();
    const CameraMatrices m = camera_.matrices();
    const double dot = m.pixelSize(float(camera_.pose().distance)), way = length(m.eye - lastEye_);
    lastEye_ = m.eye;
    if (mode_ != RunMode::Running || camera_.flight() > 0 || dt <= 0 || rate_ <= 0) return kAll;
    // Most matter is slower than half of what the fastest does.
    return (0.5 * double(live_.maxSpeed) * rate_ / units::hours(1.0) + way / dt) / dot;
}

void Engine::drain() {
    for (uint32_t i = 0; i < kFrameSlots; ++i) {  // oldest first
        Slot& s = slots_[(frame_ + i) % kFrameSlots];
        if (s.pending) collect(s);
    }
    device_.waitIdle();
}

void Engine::collect(Slot& s) {
    s.pending = false;
    // What a GPU leaves behind that has given up is no result.
    if (!device_.done(vkWaitForFences(device_.handle(), 1, &s.fence, VK_TRUE, UINT64_MAX), "vkWaitForFences")) return;
    const double seen = appSeconds();
    vkResetFences(device_.handle(), 1, &s.fence);
    if (const uint32_t landing = std::exchange(s.probed, 0); landing == landing_ && camera_.grounded()) readGround(uint32_t(&s - slots_));

    std::array<uint64_t, kStamps> t;
    const uint32_t marks = uint32_t(s.marks.size());
    auto read = [&](uint32_t first, uint32_t count) {
        return vkGetQueryPoolResults(device_.handle(), s.queries, first, count, count * sizeof(uint64_t), &t[first],
                                     sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS;
    };
    if (device_.hasTimestamps() && read(0, marks + 2) && (!s.drawn || read(kPictureStamp, 1 + Renderer::kParts))) {
        auto ns = [&](uint64_t from, uint64_t to) { return double((to - from) & device_.timestampMask()) * device_.timestampPeriodNs(); };
        std::array<double, GpuSim::kPassCount> time{}, count{};
        for (uint32_t i = 0; i < marks; ++i) {
            time[size_t(s.marks[i].pass)] += ns(t[i], t[i + 1]);
            count[size_t(s.marks[i].pass)] += s.marks[i].count;
        }
        for (size_t p = 0; p < passNs_.size(); ++p) {
            if (count[p] == 0) continue;
            passNs_[p] += (time[p] / count[p] - passNs_[p]) * (passSeen_[p] ? 0.25 : 1.0);
            passSeen_[p] = true;
        }
        passMeasured_ |= marks > 0;
        // Sorting is the same work whatever the particles do: when it takes longer, the GPU runs slower.
        if (const size_t sort = size_t(GpuSim::Pass::Sort); count[sort] > 0) bestSortNs_ = std::min(bestSortNs_, time[sort] / count[sort]);
        constexpr uint32_t kPictureEnd = kStamps - 1;
        const double solve = ns(t[0], t[marks + 1]) * 1e-6, draw = s.drawn ? ns(t[kPictureStamp], t[kPictureEnd]) * 1e-6 : 0;
        const uint64_t begin = t[s.drawn && !s.drawnLast ? kPictureStamp : 0], end = t[s.drawnLast ? kPictureEnd : marks + 1];
        if (s.drawn && s.still) {
            stillMs_ += (draw - stillMs_) * 0.5;  // says nothing about how long one takes when they have to come fast
        } else if (s.drawn) {
            // Over about a tenth of a second, also where few pictures come in that time.
            const double fresh = drawMs_ > 0 ? std::clamp(ns(gpuEnd_, end) * 1e-9 / 0.11, 0.15, 0.5) : 1.0;
            drawMs_ += (draw - drawMs_) * fresh;
            stillMs_ = drawMs_ * (1 + kDotShare * (1 / double(scale_ * scale_) - 1));  // until there is one
            for (uint32_t p = 0; p < Renderer::kParts; ++p) partMs_[p] += (ns(t[kPictureStamp + p], t[kPictureStamp + p + 1]) * 1e-6 - partMs_[p]) * fresh;
            gpuMs_ += (solve + draw - gpuMs_) * (gpuMs_ > 0 ? 0.15 : 1.0);
        } else {
            hiddenMs_ += (solve - hiddenMs_) * 0.25;
        }
        if (s.expectedMs > 0) budget_.correct((solve + draw - s.expectedMs) * 1e6);
        if (gpuEnd_) {
            idleMs_ += (std::clamp(ns(gpuEnd_, end) * 1e-6 - solve - draw, 0.0, 100.0) - idleMs_) * 0.15;
            gpuTime_ += ns(gpuEnd_, end) * 1e-9;
        }
        gpuEnd_ = end;
        const double begun = gpuTime_ - ns(begin, end) * 1e-9;
        gpuClock_.learn(begun, gpuTime_, s.handed, seen);
        through_ = gpuClock_.app(gpuTime_);
        waitMs_ += ((gpuClock_.app(begun) - s.handed) * 1e3 - waitMs_) * 0.15;
        if (s.timed) {
            const double drawn = gpuClock_.app(gpuTime_ - ns(t[kPictureEnd], end) * 1e-9);
            moments_.done(drawn, s.drawnLast ? 0 : drawn - s.foreseen);
        }
    } else if (s.timed) {
        moments_.done(0, 0);
    }
    s.timed = false;

    device_.invalidate(s.state);
    const gpu::SimState st = *s.state.as<gpu::SimState>();
    if (st.dt > 0) stepSize_ = st.dt;
    if (s.runId != runId_) {  // a run that no longer exists: its snapshots are only acknowledged
        ackPending_ |= snapshotsTaken_ != st.snapCount;
        snapshotsTaken_ = st.snapCount;
        return;
    }
    if (!s.running) return;
    live_ = st;
    // The clock may already be inside the next cycle, and a finished one may still wait for its hand-over.
    ends_.learn(double(s.cyclesDone + s.ready), clockOf(st) - st.cycleTime, st.lastCycle);
    liveTime_ = ends_.time(double(cyclesDone_), cycleTime());
    if (s.launched) {
        baseEnergy_ = totalEnergy(st);
        energyScale_ = std::max({std::abs(baseEnergy_), 0.1 * std::abs(double(st.potential)), energyAtPlay(builder_.staging())});
        baseAngular_ = angularMomentum(st);
        angularScale_ = std::max(angularScale_, length(baseAngular_));
    }
    takeSnapshots(st);
    watchBlasts(st);
}

void Engine::takeSnapshots(const gpu::SimState& st) {
    if (snapshotsTaken_ == st.snapCount) return;
    device_.invalidate(sim_->snapshotHeaders());
    device_.invalidate(sim_->snapshotData());
    const bool small = sim_->settings().small;
    if (small) device_.invalidate(sim_->snapshotStress());
    const auto* headers = sim_->snapshotHeaders().as<gpu::SimState>();
    for (; snapshotsTaken_ != st.snapCount; ++snapshotsTaken_) {
        const uint32_t k = snapshotsTaken_ % SNAPSHOT_SLOTS;
        const size_t before = size_t(k) * sim_->particles();
        const uint32_t* words = sim_->snapshotData().as<uint32_t>() + before * SNAPSHOT_WORDS;
        const uint32_t* stress = small ? sim_->snapshotStress().as<uint32_t>() + before * STRESS_WORDS : nullptr;
        watchBlasts(headers[k]);  // a picture can take several cycles, and the strongest need not be the last
        intervalPending_ |= recorder_.append(clockOf(headers[k]), headers[k], words, blastWatch_.mark(blasts_), stress);
        if (!blasts_.empty() && recorder_.endTime() < blasts_.back().time + kBlastTail) recorder_.pinSince(blasts_.back().time - kBlastLead);
        analyzer_.submit(recorder_.back());
    }
    ackPending_ = true;
}

// Whether two planets or stars of a scene are about to crash or do so right now.
bool touching(const Scene& s) {
    for (size_t i = 0; i < s.bodies.size(); ++i)
        for (size_t k = i + 1; k < s.bodies.size(); ++k) {
            const SceneBody &a = s.bodies[i], &b = s.bodies[k];
            const auto solid = [&](const SceneBody& c) { return c.kind == (s.unit.length > 1 ? ClumpKind::Star : ClumpKind::Planet); };
            if (solid(a) && solid(b) && length(a.pos - b.pos) < 1.3f * (a.radius + b.radius)) return true;
        }
    return false;
}

// Small worlds meet far slower than sound travels in rock. No front sets out that would shine or be heard.
void Engine::watchBlasts(const gpu::SimState& st) {
    const double finished = clockOf(st) - st.cycleTime;
    if (mode_ == RunMode::Staged || sim_->settings().small || sim_->settings().galaxies.gas || finished <= blastWatch_.time()) return;
    if (scene_.mixed) {  // what a black hole tears up crashes into itself all the time
        if (touching(scene_)) touched_ = finished;
        if (std::abs(finished - touched_) > kTouching) return;
    }
    blastWatch_.feed(finished, st.frontPower, {st.frontX, st.frontY, st.frontZ}, shockScale_, blasts_);
    while (fronts_.size() > 1 && (fronts_[1].time <= shownTime() || fronts_.size() > 64)) fronts_.erase(fronts_.begin());
    fronts_.push_back({finished, st.frontPower});
}

void Engine::takeAnalysis() {
    Analyzer::Result r;
    while (analyzer_.poll(r)) {
        if (r.event) {
            bookmarks_.push_back(*r.event);
            const bool galaxies = builder_.staging().params.galaxies();
            const char* const kNames[] = {"Impact", galaxies ? "Merger" : "Collision", galaxies ? "Closest pass" : "Past a black hole"};
            const double lunar = r.event->massLunar * builder_.staging().params.unit().mass();
            THEIA_LOGI("%s at %.2f h, %.2f %s", kNames[size_t(r.event->type)], units::hours(r.event->time),
                       galaxies ? lunar * units::kLunarMass / units::kSunEarths / 1e9 : lunar, galaxies ? "billion Suns" : "lunar masses");
            recorder_.pinNearest(r.event->time);
            if (const double soft = softHit(*r.event); mode_ == RunMode::Running && soft > 0) feel(soft);
        }
        if (Snapshot* s = recorder_.find(r.serial)) {  // it may have been thinned away meanwhile
            s->clumps = r.analysis.clumps;
            s->outcome = r.analysis.outcome;
            s->analyzed = true;
            writeMembership({s->words.get(), size_t(sim_->particles()) * SNAPSHOT_WORDS}, r.analysis.membership);
            recorder_.rest(*s);
        }
        clumps_ = std::move(r.analysis.clumps);
        outcome_ = r.analysis.outcome;
        membership_ = std::move(r.analysis.membership);
        analyzedAt_ = r.time;
        ++membershipVersion_;
    }
}

void Engine::waitForAnalysis() {
    drain();
    analyzer_.waitIdle();
    takeAnalysis();
}

// --- Staging --------------------------------------------------------------------------------------

void Engine::setParams(const ImpactParams& p, bool picked) {
    if (mode_ != RunMode::Staged) {  // all of a crash is settled by now, but not how the rest of it is calculated
        params_.shockEngine = p.shockEngine;
        sim_->useShockEngine(p.shockEngine);
        return;
    }
    launchPending_ = false;  // a START was for the crash as it was then
    const auto same = [](const PlacedBody& a, const PlacedBody& b) { return a.type == b.type && length(a.pos - b.pos) == 0 && length(a.vel - b.vel) == 0; };
    if (!std::equal(p.bodies.begin(), p.bodies.end(), params_.bodies.begin(), params_.bodies.end(), same)) {  // another scene
        choose(-1);
        namesAnew_ = true;
    }
    // Crashes of planets are all of one size, so a camera that somebody has placed stays where it is. A scene can be a hundred times
    // as wide as the one before: from the old place one of its bodies is a dot, or behind the camera.
    unseen_ |= p.scene() != params_.scene() || (picked && p.scene());
    params_ = p;
    stageDirty_ = true;
    lastEdit_ = now_;
}

void Engine::applyStaging() {
    stageDirty_ = false;
    ImpactParams p = params_;
    if (!p.particleCount) p.particleCount = p.galaxies() ? std::max(autoParticles_, kUsualInGalaxies) : autoParticles_;
    p = sanitized(p);
    p.particleCount = std::max(p.particleCount, fewestFor(p));
    const ImpactParams old = builder_.staging().params;
    const double targetSpin = builder_.staging().target.spin, impactorSpin = builder_.staging().impactor.spin;
    const uint64_t matter = builder_.placement();
    // In a scene names go by mass. The camera stays with the body that it followed, whatever that is called now.
    const std::vector<BodyState>& before = builder_.staging().bodies;
    const size_t tracked = size_t(std::find_if(before.begin(), before.end(), [&](const BodyState& b) { return b.id == trackId_; }) - before.begin());
    const size_t many = before.size();
    const Staging& s = builder_.stage(p);
    if (trackId_ && tracked < many) {
        if (s.bodies.size() == many) trackId_ = followId_ = s.bodies[tracked].id;
        else snap(CameraSnap::Auto);
    }
    if (!sim_->madeFor(p.particleCount, p.small())) applyParticleCount(p.particleCount);
    const auto same = [](const PlacedBody& a, const PlacedBody& b) { return a.sameMatter(b); };
    // The particles of a galaxy each go their own way from the start, so they are not just shifted.
    rebuild_ |= builder_.placement() != matter || !std::equal(p.bodies.begin(), p.bodies.end(), old.bodies.begin(), old.bodies.end(), same) ||
                (p.galaxies() && p.bodies != old.bodies) ||
                s.target.spin != targetSpin || s.impactor.spin != impactorSpin || p.coolingBoost != old.coolingBoost ||
                p.shockEngine != old.shockEngine;
    double moved = 0;
    const std::vector<const BodyState*> bodies = s.solid();
    for (size_t k = 0; k < std::min(bodies.size(), placed_.size()); ++k) moved += length(bodies[k]->pos - placed_[k]);
    if (rebuild_) work_ = Work::Upload;
    else if (work_ == Work::None && moved > 1e-9) work_ = Work::Translate;
    rebuild_ = false;
}

void Engine::applyParticleCount(uint32_t n) {
    drain();
    SimSettings settings = settingsFor(builder_.staging());
    settings.particles = n;
    sim_->configure(settings);
    snapshotsTaken_ = 0;
    for (Slot& s : slots_) {
        device_.destroy(s.staging);
        s.staging = device_.createBuffer(sim_->stagingBytes(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Upload);
        s.snapA = s.snapB = s.membership = s.crust = 0;
    }
    recorder_.reset(n, options_.recorder, kFirstInterval, snapshotWords(sim_->settings().small));
    membership_.clear();
    if (renderer_) renderer_->bindSim(*sim_);
    rebuild_ = true;
}

// The pace this GPU holds through an impact with that many particles, going by the measured cost.
double Engine::staminaPace(double particles) const {
    const double here = sim_->particles();
    const double step = GpuSim::stepCost(passNs_) * 1e-9 * particles * std::log2(particles) / std::log2(here);  // seconds
    return kPhysicsShare / step * stepSize_ * kImpactStep * std::cbrt(here / particles) / kPace;
}

// The solver waits for the last change, so that a slider moves planets and not physics.
bool Engine::editing() const { return !launchPending_ && now_ - lastEdit_ <= kEditPause; }

// Picks the particle count this GPU can move at a good pace, from the cost of the settling steps.
void Engine::measureParticleCount() {
    if (autoMeasured_ || params_.particleCount || !passMeasured_ || work_ != Work::None || drifted_) return;
    if (params_.galaxies()) return;  // they do not have to settle, so there is nothing to go by
    // A few steps are enough once the GPU has had time to reach its working clock.
    const bool warmedUp = options_.settleCycles - settleLeft_ >= kMeasureCycles && now_ - settleBegan_ > kMeasureAfter;
    if (settleLeft_ > 0 && !warmedUp) return;
    autoMeasured_ = true;
    uint32_t best = kTiers[0];
    for (uint32_t n : kTiers)
        if (staminaPace(n) >= kReserve) best = n;  // the most detail that plays at normal pace with room to spare
    stageDirty_ |= best != sim_->particles();
    autoParticles_ = best;
}

void Engine::start() {
    if (mode_ == RunMode::Staged) launchPending_ = true;
}

void Engine::prepareSolver() {
    if (mode_ != RunMode::Staged || held()) return;
    if (stageDirty_) applyStaging();
    // Moved bodies start over from their pristine arrangement, so equal parameters give equal runs.
    if (drifted_ && !grabbing_ && work_ == Work::None && !editing()) work_ = Work::Upload;
    measureParticleCount();
    if (stageDirty_) applyStaging();
    if (work_ == Work::Upload) {
        sim_->configure(settingsFor(builder_.staging()));
        builder_.particles(particles_);
        materials_.resize(particles_.size());
        for (size_t i = 0; i < particles_.size(); ++i) materials_[i] = particles_[i].material;
        if (crustPlacement_ != builder_.placement()) markPlanets(0, 0, builder_.placement());
    }
    if (launchPending_ && work_ == Work::None && !drifted_ && settleLeft_ == 0 && !sim_->cycleInProgress()) beginRun();
}

// What is seen on the planets stays with their matter, for planets that have turned so far.
void Engine::markPlanets(double targetTurned, double impactorTurned, uint64_t placement) {
    crust_ = builder_.crust(targetTurned, impactorTurned);
    crust_.resize(sim_->particles(), kPlain);
    homes_ = builder_.homes(targetTurned, impactorTurned);
    rims_ = builder_.rims(sim_->config().eta, kGasDense * looseness() * looseness() * 4 * kPi / 7);  // see gas.frag
    homes_.resize(2 * size_t(sim_->particles()));
    net_ = builder_.net(targetTurned, impactorTurned);
    homeHeat_ = builder_.homeHeat();
    top_ = builder_.top();
    crustPlacement_ = placement;
    ++crustVersion_;
}

void Engine::beginRun() {
    drain();
    closeUp_.reset();
    if (snap_ == CameraSnap::Manual && !startInSight()) closeUp_ = camera_.goal();
    const Staging& s = builder_.staging();
    renderer_->setMaterials(materials_, measuredRock());
    // So far the picture turned and not the planets. Now the matter at each place takes along what was seen there last.
    if (turned_[0] != 0 || turned_[1] != 0) markPlanets(turned_[0], turned_[1], 0);
    std::copy_n(turned_, 2, launched_);
    turned_[0] = turned_[1] = 0;
    recorder_.reset(sim_->particles(), options_.recorder, kFirstInterval, snapshotWords(sim_->settings().small));
    analyzer_.reset(materials_, sim_->config(), builder_.staging());
    bookmarks_.clear();
    blasts_.clear();
    blastWatch_.reset();
    touched_ = kNever;
    fronts_.clear();
    felt_ = 0;
    clumps_.clear();
    contacts_.clear();
    membership_.clear();
    ++membershipVersion_;
    outcome_ = {};
    ++runId_;
    cyclesDone_ = 0;
    ends_.reset(0);
    planCoast(0);
    live_ = {};
    baseEnergy_ = 0;  // both are measured with the first results. Until then nothing has drifted
    baseAngular_ = {};
    liveTime_ = liveShown_ = 0;
    pacer_.reset();
    branchedAt_ = -1;
    const Measure measure = measureOf(s);
    angularScale_ = measure.spin;
    shockScale_ = measure.power;
    launchPending_ = false;
    launchNow_ = true;
    mode_ = RunMode::Running;
    const ImpactParams& p = s.params;
    if (p.scene()) {
        std::string who;
        for (const PlacedBody& b : p.bodies) {
            char one[128];
            constexpr const char* kNames[] = {"planet", "star", "black hole", "galaxy"};
            std::snprintf(one, sizeof one, ", %s of %.4g at %.4g %.4g %.4g with %.4g %.4g %.4g", kNames[size_t(b.type)], b.mass, b.pos.x, b.pos.y, b.pos.z,
                          b.vel.x, b.vel.y, b.vel.z);
            who += one;
        }
        THEIA_LOGI("Start with %u particles in a scene%s, seed %llu", p.particleCount, who.c_str(), static_cast<unsigned long long>(p.seed));
        return;
    }
    THEIA_LOGI("Start with %u particles: %s%.0f degrees, speed %.2f, Theia %.2f, iron %.2f, turning %.1f and %.1f times in 24 h, "
               "cooling %.0f, seed %llu%s%s%s", p.particleCount, p.small() ? "small, cold worlds, " : "",
               p.angleDeg, p.velocity, p.massRatio, p.coreFraction, p.targetSpin, p.impactorSpin, p.coolingBoost, static_cast<unsigned long long>(p.seed),
               p.custom ? ", aimed by hand" : "", p.shockEngine && !p.small() ? ", shock engine" : "", p.measured() ? ", real rock" : "");
}

// --- Solver ---------------------------------------------------------------------------------------

// Makes the solver's state and any snapshots readable for the CPU once the commands are done. The next cycle, which writes the
// state, waits for the copy.
void Engine::copyState(VkCommandBuffer cmd, const vk::Buffer& to) {
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_TRANSFER_BIT,
                VK_ACCESS_2_TRANSFER_READ_BIT);
    const VkBufferCopy region{0, 0, sizeof(gpu::SimState)};
    vkCmdCopyBuffer(cmd, sim_->stateBuffer().handle, to.handle, 1, &region);
    vk::barrier(cmd, VK_PIPELINE_STAGE_2_TRANSFER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_HOST_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_HOST_READ_BIT);
}

// Two bodies of a scene can close in on each other so fast that a step as long as before would put them inside each other.
// Who meets whom after the first hit is not known at the start, so every picture looks a little ahead.
void Engine::foresee(VkCommandBuffer cmd) {
    std::vector<Mover> bodies;
    std::vector<uint32_t> ids;
    const auto add = [&](uint32_t id, const Vec3d& pos, const Vec3d& vel, double mass, double radius, bool hole, bool minor) {
        bodies.push_back({pos, vel, mass, hole ? 0 : radius, hole ? radius : 0, minor});
        ids.push_back(id);
    };
    for (const Clump& c : clumps_)
        if (c.kind != ClumpKind::Clump) add(c.id, c.pos, c.vel, c.mass, c.radius, c.kind == ClumpKind::Hole, params_.stars() && c.kind == ClumpKind::Planet);
    if (clumps_.empty())
        for (const BodyState& b : builder_.staging().bodies) add(b.id, b.pos, b.vel, b.mass, b.radius, b.type == BodyType::Hole, b.point);
    const double from = clumps_.empty() ? 0.0 : analyzedAt_;
    // Once a meeting has begun it counts until it is over, even when nobody can tell the two apart any more.
    std::erase_if(contacts_, [&](const gpu::Touch& c) { return c.at > liveTime_ || c.end <= liveTime_; });
    for (const Meeting& m : touches(bodies, liveTime_ + kLookAhead - from, kTouchRoom)) {
        const Mover &a = bodies[size_t(m.a)], &b = bodies[size_t(m.b)];
        const double at = from + m.time, in = (m.distance - (2 - kTouchRoom) * (a.radius + b.radius)) / m.speed;
        // A planet beside stars has no particles of its own.
        const auto density = [](const Mover& x) { return x.minor ? 0 : x.mass / (4.0 / 3.0 * kPi * x.radius * x.radius * x.radius); };
        gpu::Touch c = sim_->touchOf(at, at + in, m.speed, std::max(density(a), density(b)));
        const auto [one, other] = std::minmax(ids[size_t(m.a)], ids[size_t(m.b)]);
        c.who = one | other << 8;
        const auto known = std::find_if(contacts_.begin(), contacts_.end(), [&](const gpu::Touch& x) { return x.who == c.who; });
        if (known != contacts_.end()) *known = c;
        else contacts_.push_back(c);
    }
    std::sort(contacts_.begin(), contacts_.end(), [](const gpu::Touch& a, const gpu::Touch& b) { return a.at < b.at; });
    sim_->recordTouches(cmd, contacts_);
}

void Engine::recordSolver(VkCommandBuffer cmd, Slot& s, double dt) {
    vkCmdResetQueryPool(cmd, s.queries, 0, kPictureStamp);
    uint32_t query = 0;
    auto stamp = [&] { vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, s.queries, query++); };
    s.marks.clear();
    s.launched = false;
    s.expectedMs = 0;
    auto finish = [&] {
        stamp();
        copyState(cmd, s.state);
        s.runId = runId_;
        s.cyclesDone = cyclesDone_;
        s.ready = sim_->cycleReady();
        s.running = mode_ != RunMode::Staged;
    };
    if (held()) {  // what is due stays due
        budget_.measured(0);
        stamp();
        finish();
        return;
    }

    if (ackPending_) sim_->recordSnapshotAck(cmd, snapshotsTaken_);
    if (intervalPending_) sim_->recordSnapshotInterval(cmd, recorder_.interval());
    ackPending_ = intervalPending_ = false;

    bool full = false;  // one complete cycle, however long it takes
    const Staging& staged = builder_.staging();
    const std::vector<const BodyState*> bodies = staged.solid();
    switch (work_) {
        case Work::Upload:
            sim_->recordUpload(cmd, s.staging, particles_);
            settleLeft_ = staged.params.galaxies() ? 1 : options_.settleCycles;  // they only have to know their own pull
            settleBegan_ = now_;
            drifted_ = false;
            full = !passMeasured_;  // nobody knows yet how much fits into a frame
            break;
        case Work::Translate: {
            std::vector<Vec3f> ways;
            for (size_t k = 0; k < bodies.size(); ++k) ways.push_back(toFloat(bodies[k]->pos - placed_[k]));
            sim_->recordTranslate(cmd, ways);
            drifted_ = true;
            break;
        }
        case Work::Restore:
            sim_->recordRestore(cmd, s.staging, restoreState_, restoreAt_, clockOf(restoreAt_) + recorder_.interval());
            sim_->fly(coast_);
            full = true;  // the picture waits for it
            break;
        case Work::None: {
            full = launchNow_;
            if (!launchNow_) break;
            std::vector<Vec3f> velocities;  // on top of its own, which a particle of a galaxy has from the start
            if (!staged.params.galaxies())
                for (const BodyState* b : bodies) velocities.push_back(toFloat(b->vel));
            const TrajectoryPrediction& way = staged.approach;
            if (sim_->config().holes) sim_->recordHoles(cmd, holesOf(staged));
            sim_->recordLaunch(cmd, velocities, way.contactTime, way.hits && !staged.params.scene() ? way.impactSpeed : 0.0);
            sim_->fly(coast_);
            s.launched = true;
            launchNow_ = false;
            break;
        }
    }
    if (work_ == Work::Upload || work_ == Work::Translate) {
        placed_.clear();
        for (const BodyState* b : bodies) placed_.push_back(b->pos);
    }
    work_ = Work::None;
    if (mode_ == RunMode::Running && staged.params.scene() && !staged.params.galaxies()) foresee(cmd);

    stamp();
    const bool governed = options_.solverMs <= 0 && !background_;
    if (!governed) {
        budget_.once((options_.solverMs > 0 ? options_.solverMs : kBackgroundMs) * 1e6);
    } else {
        if (governor_.plan().full) budget_.measured((through() - s.handed) * 1e9);
        budget_.begin(governor_.plan().solverMs * 1e6);
    }
    const GpuSim::Mark mark = [&](const GpuSim::Slice& slice) {
        s.marks.push_back(slice);
        budget_.spend(passNs_[size_t(slice.pass)] * slice.count);
        stamp();
    };
    const GpuSim::Admit admit = [&](const GpuSim::Slice& slice) -> uint32_t {
        if (s.marks.size() >= kMaxMarks) return 0;
        const uint32_t least = GpuSim::divisible(slice.pass) ? std::min(GpuSim::portion(slice.pass), slice.count) : slice.count;
        return budget_.admit(slice.count, least, passNs_[size_t(slice.pass)]);
    };
    auto room = [&] { return passMeasured_ && budget_.left() && s.marks.size() + 2 < kMaxMarks; };
    auto shown = [&] { return double(cyclesDone_) - 2.0 + pacer_.shown(); };  // where the picture is, in cycles

    if (full) {
        sim_->recordCycle(cmd, nullptr, mark);
        sim_->recordHandover(cmd);
        if (mode_ == RunMode::Staged) --settleLeft_;
    }
    if (mode_ == RunMode::Staged) {
        pacer_.reset();
        while (settleLeft_ > 0 && !drifted_ && !editing() && room() && sim_->recordCycle(cmd, admit, mark)) {
            sim_->recordHandover(cmd);
            --settleLeft_;
        }
    } else if (mode_ == RunMode::Running && !full && hidden()) {
        // No picture to keep an even pace for: every finished cycle is handed over at once.
        while (sim_->cycleReady() || (room() && sim_->recordCycle(cmd, admit, mark))) {
            totalSteps_ += sim_->flying() ? 0 : GpuSim::kCycle;
            sim_->recordHandover(cmd);
            ++cyclesDone_;
        }
        pacer_.reset();
        liveTime_ = ends_.time(double(cyclesDone_), cycleTime());
        liveShown_ = std::max(liveShown_, ends_.time(shown(), cycleTime()));
    } else if (mode_ == RunMode::Running && !full) {
        const double h = cycleTime();
        auto phase = [&] { return double(cyclesDone_) + sim_->progress(passNs_); };
        const double from = phase(), before = shown(), wasAt = ends_.time(before, h);
        bool limited = false;
        pacer_.begin(dt, ends_.way(before, pace() * dt, h));
        const bool flew = sim_->flying();
        while (true) {  // the solver stays one cycle ahead, so the way goes on when the picture gets there
            if (!sim_->cycleReady() && (limited = !room() || !sim_->recordCycle(cmd, admit, mark))) break;
            if (!pacer_.wantsCycle()) break;
            totalSteps_ += sim_->flying() ? 0 : GpuSim::kCycle;
            sim_->recordHandover(cmd);
            pacer_.handOver();
            ++cyclesDone_;
        }
        // A frame in which nothing could start, as no cost is known yet, says nothing about what the solver can do.
        pacer_.end(sim_->progress(passNs_), phase() - from, budget_.load(), limited && passMeasured_);
        if (flew && !sim_->flying()) pacer_.newWork();
        liveTime_ = ends_.time(double(cyclesDone_), h);
        // The clock goes exactly as the matter does, or names and camera would run away from it. Only where several cycles fit
        // into one frame does the picture get to one whose results are not back. Such news it takes in over several frames.
        const double exact = ends_.time(shown(), h), late = wasAt - liveShown_;
        liveShown_ = std::max(liveShown_, exact - late * (1.0 - ease(kClockNews, dt)));
    }

    if (governed) budget_.end();
    s.expectedMs = governed ? budget_.spent() * 1e-6 + (s.drawn ? drawMs_ : 0) : 0;
    finish();
}

void Engine::pause() {
    launchPending_ = false;  // a run that waits for its planets to settle does not begin
    if (mode_ != RunMode::Running) return;
    mode_ = RunMode::Paused;
    THEIA_LOGI("Paused at %.2f h", units::hours(liveTime_));
}

void Engine::resume() {
    playing_ = false;
    if (mode_ != RunMode::Paused && mode_ != RunMode::Replay) return;
    mode_ = RunMode::Running;
    THEIA_LOGI("Goes on at %.2f h", units::hours(liveTime_));
}

void Engine::setSpeed(float speed) { speed_ = std::clamp(speed, 0.02f, 1000.0f); }

void Engine::setShare(float share) { share_ = share > 0 ? std::clamp(share, 0.1f, 1.0f) : 0.0f; }

void Engine::reset() {
    mode_ = RunMode::Staged;
    ++runId_;
    launchPending_ = launchNow_ = playing_ = false;
    recorder_.reset(sim_->particles(), options_.recorder, kFirstInterval, snapshotWords(sim_->settings().small));
    analyzer_.reset(materials_, sim_->config(), builder_.staging());
    bookmarks_.clear();
    blasts_.clear();
    blastWatch_.reset();
    touched_ = kNever;
    fronts_.clear();
    felt_ = 0;
    clumps_.clear();
    contacts_.clear();
    membership_.clear();
    ++membershipVersion_;
    outcome_ = {};
    live_ = {};
    liveTime_ = liveShown_ = playhead_ = 0;
    branchedAt_ = -1;
    trackId_ = 0;
    sky_ = {};
    ++landing_;
    stageDirty_ = rebuild_ = true;
    newScene_ = true;
    if (snap_ == CameraSnap::Track) snap(CameraSnap::Auto);
    if (snap_ == CameraSnap::Ground) snap(CameraSnap::Ground);  // another Earth, before the impact
}

// --- Replay ---------------------------------------------------------------------------------------

void Engine::scrubTo(double hours) {
    if (mode_ == RunMode::Staged || recorder_.empty()) return;
    mode_ = RunMode::Replay;
    playing_ = false;
    playhead_ = std::clamp(units::fromHours(hours), recorder_.startTime(), recorder_.endTime());
}

void Engine::replay(float speed) {
    if (mode_ == RunMode::Staged || recorder_.empty() || speed == 0.0f) return;
    if (mode_ != RunMode::Replay) playhead_ = recorder_.endTime();
    // Playing on from the end it runs toward starts over at the other end.
    if (speed > 0 && playhead_ >= recorder_.endTime()) playhead_ = recorder_.startTime();
    if (speed < 0 && playhead_ <= recorder_.startTime()) playhead_ = recorder_.endTime();
    mode_ = RunMode::Replay;
    replaySpeed_ = std::copysign(std::clamp(std::abs(speed), 0.1f, 4.0f), speed);
    playing_ = true;
}

void Engine::stopReplay() { playing_ = false; }

void Engine::goLive() {
    if (mode_ != RunMode::Replay) return;
    mode_ = RunMode::Paused;
    playing_ = false;
}

void Engine::advanceReplay(double dt) {
    if (mode_ != RunMode::Replay || !playing_) return;
    const double from = playhead_;
    playhead_ = std::clamp(from + replaySpeed_ * kPace * dt, recorder_.startTime(), recorder_.endTime());
    // Frames that come back from storage are asked for a few ahead, so none has to be waited for.
    const size_t was = recorder_.indexAt(from), at = recorder_.indexAt(playhead_);
    for (size_t i = was; i < at; ++i) recorder_.prefetch(i + 1 + kReplayAhead);
    for (size_t i = was; i > at; --i)
        if (i > kReplayAhead) recorder_.prefetch(i - 1 - kReplayAhead);
    auto passes = [&](double time) { return (from < time) != (playhead_ < time); };
    for (const Blast& b : blasts_)
        if (passes(b.time + kTouch)) feel(frontStrength(b.power));
    for (const ImpactEvent& e : bookmarks_)
        if (const double soft = softHit(e); soft > 0 && passes(e.time)) feel(soft);
    if (playhead_ == (replaySpeed_ > 0 ? recorder_.endTime() : recorder_.startTime())) playing_ = false;
}

void Engine::branchHere() {
    if (mode_ != RunMode::Replay || recorder_.empty()) return;
    waitForAnalysis();
    const Recorder::Bracket k = recorder_.bracket(playhead_);
    recorder_.truncate(recorder_[k.fraction < 0.5 ? k.a : k.b].time);
    const double from = recorder_.endTime();
    THEIA_LOGI("Branched at %.2f h", units::hours(from));
    std::erase_if(bookmarks_, [&](const ImpactEvent& e) { return e.time > from; });
    continueFrom(recorder_.back());
    branchedAt_ = units::hours(from);
    mode_ = RunMode::Running;
}

// How the bodies get to their crash, where that needs no solver, from this moment on. A run that goes on does so from where its
// matter was found, also if the solver took it there.
void Engine::planCoast(double from, const ParticleState* found) {
    const Staging& s = builder_.staging();
    const std::array<const BodyState*, 2> bodies{&s.target, &s.impactor};
    std::array<Vec3d, 2> pos{s.target.pos, s.impactor.pos}, vel{s.target.vel, s.impactor.vel};
    std::vector<Waypoint> way = s.coast();
    coast_.clear();
    coastEnd_ = 0;
    if (found && !way.empty()) {
        const double left = way.back().time - from;
        if (left <= 0) return;
        for (size_t k = 0, i = 0; k < 2; ++k) {
            pos[k] = vel[k] = {};
            const size_t count = bodies[k]->particles;
            for (const size_t end = i + count; i < end; ++i) {
                const Vec4f &p = found->posMass[i], &v = found->velU[i];
                pos[k] += Vec3d{p.x, p.y, p.z} * (1.0 / double(count));
                vel[k] += Vec3d{v.x, v.y, v.z} * (1.0 / double(count));
            }
        }
        way = s.coast(pos[1] - pos[0], vel[1] - vel[0], left);
    }
    if (way.empty()) return;
    const double f1 = s.impactor.mass / s.mass, f2 = s.target.mass / s.mass;
    const Vec3d middle = pos[0] * f2 + pos[1] * f1, drift = vel[0] * f2 + vel[1] * f1;
    for (const Waypoint& w : way) {
        const Vec3d at = middle + drift * w.time;
        FlightPoint p{from + w.time, {toFloat(at - w.pos * f1), toFloat(at + w.pos * f2)}, {toFloat(drift - w.vel * f1), toFloat(drift + w.vel * f2)}};
        for (size_t k = 0; k < 2; ++k) p.fastest = std::max(p.fastest, float(length(p.vel[k]) + std::abs(bodies[k]->spin) * bodies[k]->equator()));
        coast_.push_back(p);
        if (coast_.size() > 1) ends_.plan(p.time);
    }
    coastEnd_ = coast_.back().time;
}

double Engine::pace() const {
    const double asked = speed_ * kPace, left = coastEnd_ - liveShown_;
    return left > 0 ? std::min({asked, coastEnd_ / kCoastTakes, left / kCoastBrakes + staminaPace(sim_->particles()) * kPace}) : asked;
}

// Puts the solver back to a recorded moment.
void Engine::continueFrom(const Snapshot& at) {
    const size_t n = sim_->particles();
    ParticleFrame f;
    f.resize(n);
    const float rhoScale = sim_->config().rhoScale;
    const GalaxySorts& sorts = sim_->settings().galaxies;
    decodeSnapshot({at.words.get(), n * SNAPSHOT_WORDS}, f, rhoScale);
    restoreState_.posMass.resize(n);
    restoreState_.velU.resize(n);
    restoreState_.material.resize(n);
    membership_.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const bool swallowed = rhoScale > 1 && f.rho[i] <= 0;
        const float mass = sorts.gas ? float(sorts.massOf(uint32_t(i))) : sim_->config().particleMass;
        restoreState_.posMass[i] = swallowed ? Vec4f{1e6f, 1e6f, 1e6f, 0} : Vec4f{f.pos[i].x, f.pos[i].y, f.pos[i].z, mass};
        restoreState_.velU[i] = swallowed ? Vec4f{} : Vec4f{f.vel[i].x, f.vel[i].y, f.vel[i].z, f.u[i]};
        restoreState_.material[i] = materials_[i] | (at.fronts == Fronts::Noted ? at.words[i * SNAPSHOT_WORDS + 4] & 0xFFFF0000u : 0u);
        membership_[i] = uint8_t(at.words[i * SNAPSHOT_WORDS + 5] >> 24);
    }
    restoreState_.rho = std::move(f.rho);
    const uint32_t* stress = at.words.get() + n * SNAPSHOT_WORDS;
    restoreState_.stress.assign(stress, stress + (sim_->settings().small ? n * STRESS_WORDS : 0));
    restoreAt_ = at.state;
    work_ = Work::Restore;

    analyzer_.resume(materials_, sim_->config(), builder_.staging(), at);
    clumps_ = at.clumps;
    contacts_.assign(std::begin(at.state.touch), std::end(at.state.touch));
    outcome_ = at.outcome;
    analyzedAt_ = at.time;
    ++membershipVersion_;
    ++runId_;
    cyclesDone_ = 0;
    ends_.reset(at.time);
    planCoast(at.time, &restoreState_);
    live_ = at.state;
    liveTime_ = liveShown_ = at.time;
    blastWatch_.goBack(at.watch, blasts_);
    touched_ = kNever;
    fronts_ = {{at.time, at.state.frontPower}};
    felt_ = size_t(std::count_if(blasts_.begin(), blasts_.end(), [&](const Blast& b) { return b.time + kTouch <= at.time; }));
    pacer_.reset();
    windowStart_ = -1;  // the clock has jumped, which is no pace
    playing_ = false;
}

// --- Saved runs -----------------------------------------------------------------------------------

// Lets the solver finish the cycle it is in and records where that ends, so that a saved run ends where
// the live one stands and not at the last moment that happened to be due.
void Engine::recordPresent() {
    drain();
    // Nothing has happened since the last recorded moment, as in a run that was only opened.
    if (device_.lost() || work_ != Work::None || launchNow_ || (cyclesDone_ == 0 && !recorder_.empty())) return;
    const vk::Buffer& state = slots_[0].state;      // free while the GPU is idle
    auto run = [&](const std::function<void(VkCommandBuffer)>& record) {
        device_.immediate([&](VkCommandBuffer cmd) {
            record(cmd);
            copyState(cmd, state);
        });
        if (device_.lost()) return;
        device_.invalidate(state);
        live_ = *state.as<gpu::SimState>();
        takeSnapshots(live_);
    };
    run([&](VkCommandBuffer cmd) {
        if (ackPending_) sim_->recordSnapshotAck(cmd, snapshotsTaken_);
        ackPending_ = false;
        sim_->recordCycle(cmd);
    });
    if (recorder_.empty() || recorder_.endTime() < clockOf(live_))
        run([&](VkCommandBuffer cmd) { sim_->recordSnapshot(cmd, snapshotsTaken_); });
    ends_.learn(double(cyclesDone_ + 1), clockOf(live_), live_.lastCycle);  // the finished cycle still waits for its hand-over
    liveTime_ = ends_.time(double(cyclesDone_), cycleTime());
}

SavedRun Engine::capture(bool present) {
    SavedRun run;
    if (mode_ == RunMode::Staged) return run;
    if (present) {
        recordPresent();
        waitForAnalysis();
    }
    run.params = params_;
    run.params.particleCount = sim_->particles();
    run.baseEnergy = baseEnergy_;
    run.energyScale = energyScale_;
    run.angularScale = angularScale_;
    run.shockScale = shockScale_;
    run.baseAngular = baseAngular_;
    run.branchedAtHours = branchedAt_;
    run.interval = recorder_.interval();
    if (mode_ == RunMode::Replay) run.playhead = playhead_;
    std::copy_n(launched_, 2, run.turned);
    run.boiled = boiled_;
    run.bookmarks = bookmarks_;
    run.blasts = blasts_;
    run.materials = materials_;
    for (size_t i = 0; i < recorder_.size(); ++i) run.moments.push_back(recorder_[i]);
    publish();
    return run;
}

void Engine::open(SavedRun run) {
    if (run.moments.empty()) return;
    drain();
    unseen_ |= params_.scene() || run.params.scene();
    params_ = run.params;
    builder_.stage(sanitized(params_));
    const uint32_t n = uint32_t(run.materials.size());
    if (!sim_->madeFor(n, params_.small())) applyParticleCount(n);
    sim_->configure(settingsFor(builder_.staging()));
    materials_ = std::move(run.materials);
    if (renderer_) renderer_->setMaterials(materials_, measuredRock());
    turned_[0] = turned_[1] = 0;
    boiled_ = run.boiled;
    std::copy_n(run.turned, 2, launched_);
    markPlanets(launched_[0], launched_[1], 0);
    stageDirty_ = rebuild_ = drifted_ = launchPending_ = launchNow_ = false;
    aiming_ = grabbing_ = dragged_ = false;
    settleLeft_ = 0;

    recorder_.reset(n, options_.recorder, run.interval, snapshotWords(params_.small()));
    recorder_.adopt(std::move(run.moments));
    bookmarks_ = std::move(run.bookmarks);
    blasts_ = std::move(run.blasts);
    baseEnergy_ = run.baseEnergy;
    energyScale_ = run.energyScale;
    angularScale_ = run.angularScale;
    shockScale_ = run.shockScale;
    baseAngular_ = run.baseAngular;
    branchedAt_ = run.branchedAtHours;
    continueFrom(recorder_.back());
    mode_ = RunMode::Paused;
    if (run.playhead >= 0) scrubTo(units::hours(run.playhead));

    trackId_ = 0;
    newScene_ = true;
    if (!autoFrame_ && snap_ != CameraSnap::Manual) snap(CameraSnap::Auto);  // what it looked at is not there any more
    sky_ = {};
    cameraReady_ = false;  // another world: no sliding there from the old one
    THEIA_LOGI("Opened a run of %u particles at %.2f h", n, units::hours(recorder_.endTime()));
    publish();
}

void Engine::loadReplayFrame(Slot& s, uint32_t index) {
    const Recorder::Bracket k = recorder_.bracket(playhead_);
    const Renderer::SlotInputs in = renderer_->inputs(index);
    auto load = [&](const Snapshot& snap, uint64_t& held, uint32_t* out) {
        const uint64_t key = snap.serial * 2 + snap.analyzed;  // the analysis adds the clump bytes
        if (held == key) return;
        std::memcpy(out, snap.words.get(), size_t(sim_->particles()) * SNAPSHOT_WORDS * 4);
        held = key;
    };
    if (recorder_[k.a].serial * 2 + 1 != s.snapA) recorder_.prefetch(k.a);  // both at once, and as a whole
    if (recorder_[k.b].serial * 2 + 1 != s.snapB) recorder_.prefetch(k.b);
    load(recorder_[k.a], s.snapA, in.snapA);
    load(recorder_[k.b], s.snapB, in.snapB);
}

// --- Picture --------------------------------------------------------------------------------------

double Engine::shownTime() const {
    return mode_ == RunMode::Staged ? 0.0 : mode_ == RunMode::Replay ? playhead_ : liveShown_;
}

const gpu::SimState& Engine::shownState() const {
    if (mode_ != RunMode::Replay) return live_;
    const Recorder::Bracket k = recorder_.bracket(playhead_);
    return recorder_[k.fraction < 0.5 ? k.a : k.b].state;
}

void Engine::updateScene(double dt) {
    const Staging& staging = builder_.staging();
    if (staging.params.scene()) {
        scene_ = mode_ == RunMode::Staged ? mixedFromStaging(staging, 0)
               : mode_ == RunMode::Replay ? mixedFromRecording(staging, recorder_, playhead_)
                                          : mixedFromAnalysis(staging, recorder_, clumps_, outcome_, analyzedAt_, live_, liveShown_);
        if (mode_ != RunMode::Staged) {
            const std::array<Disc, MAX_POINTS> discs = discs_.at(recorder_, mode_ == RunMode::Replay ? nullptr : &live_, scene_.time);
            const std::vector<const BodyState*> points = staging.points();
            for (SceneHole& h : scene_.holes)
                for (size_t k = 0; k < points.size(); ++k)
                    if (points[k]->id == h.id) h.disc = discs[k];
        }
    } else if (mode_ == RunMode::Replay) {
        Scene s = sceneFromRecording(recorder_, playhead_);
        if (s.hasEarth()) scene_ = std::move(s);  // the newest snapshots may still be in analysis
        else scene_.time = playhead_;
    } else if (mode_ == RunMode::Staged || clumps_.empty()) {
        scene_ = sceneFromStaging(staging);
    } else {
        scene_ = sceneFromAnalysis(clumps_, outcome_, analyzedAt_, liveShown_);
    }
    scene_.unit = staging.params.unit();
    auto fade = [&](float& v, uint32_t bit) {
        const float goal = overlays_ & bit ? 1.0f : 0.0f, step = float(dt) * 5.0f;
        v = goal > v ? std::min(goal, v + step) : std::max(goal, v - step);
    };
    fade(gridFade_, OVERLAY_GRID);
    fade(rocheFade_, OVERLAY_ROCHE);
    fade(escapeFade_, OVERLAY_ESCAPE);
}

// What the viewer on the ground looks up to, from Earth's center: Theia until it hits, then the place where it does,
// later the largest piece that is left or else most of the debris. Zero when there is nothing.
Vec3d Engine::overhead() const {
    const Vec3d earth = toDouble(scene_.earth().pos);
    const SceneBody* most = nullptr;
    for (const SceneBody& b : scene_.bodies)
        if (b.kind != ClumpKind::Earth && b.massLunar > 0.25 && b.distance < 20.0 && (!most || b.massLunar > most->massLunar)) most = &b;
    if (most) return toDouble(most->pos) - earth;
    const TrajectoryPrediction& way = builder_.staging().approach;
    if (way.hits && std::abs(shownTime() - way.contactTime) < units::fromHours(0.4)) return way.contactPos;
    return sky_ * 3.0;
}

// Beside what there is to see, on the side above the plane of the orbits, so that it stands in the sky in front of the
// viewer. Before the impact that is the place that Theia hits.
void Engine::stand() {
    const Staging& st = builder_.staging();
    const double left = st.approach.contactTime - shownTime();
    const bool before = st.approach.hits && left > 0;
    Vec3d way = before ? st.approach.contactPos : overhead();
    if (length(way) < 1e-6) way = {1, 0, 0};
    way = normalize(way);
    constexpr double kAside = 46.0 * kPi / 180;
    const Vec3d north = std::abs(way.z) < 0.99 ? normalize(Vec3d{0, 0, 1} - way * way.z) : Vec3d{1, 0, 0};
    Vec3d place = way * std::cos(kAside) + north * std::sin(kAside);
    if (before) {  // the ground turns until then
        const double turn = -st.target.spin * left;
        place = {place.x * std::cos(turn) - place.y * std::sin(turn), place.x * std::sin(turn) + place.y * std::cos(turn), place.z};
    }
    camera_.land(place, way);
    camera_.ground().setGround(scene_.earth().radius, {});
    groundTime_ = shownTime();
}

double Engine::groundBin() const {
    return std::max(std::cbrt(4.19 / double(sim_->particles())), 4.0 / double(GROUND_BINS));
}

// How high the rock reaches under the eye. What flies above it, past a gap, is no ground.
void Engine::readGround(uint32_t index) {
    const vk::Buffer& counted = *renderer_->inputs(index).ground;
    device_.invalidate(counted);
    const int32_t* bin = counted.as<int32_t>();
    int32_t top = 0, empty = 0;
    std::array<const int32_t*, 2> last{};
    for (uint32_t b = 0; b < GROUND_BINS && empty < 2; ++b, bin += GROUND_WORDS) {
        if (bin[0] == 0) {
            if (top) ++empty;
            continue;
        }
        empty = 0;
        top = bin[1];
        last = {last[1], bin};
    }
    const int32_t* sky = counted.as<int32_t>() + SKY_OFFSET;
    sky_ = Vec3d{double(sky[1]), double(sky[2]), double(sky[3])} / (double(SKY_WAY) * std::max(sky[0], 1));
    if (length(sky_) < 0.25 || uint32_t(sky[0]) < sim_->particles() / 2000) sky_ = {};
    if (std::exchange(looking_, false)) stand();
    if (!top) return;
    Vec3d v{};
    double count = 0;
    for (const int32_t* b : last)
        if (b) {
            v += Vec3d{double(b[2]), double(b[3]), double(b[4])} / double(GROUND_SPEED);
            count += b[0];
        }
    camera_.ground().setGround(double(top) / double(GROUND_HEIGHT), v / count);
}

void Engine::updateNight(bool first) {
    const Staging& s = builder_.staging();
    const Vec3d sun = sunAt(s, recorder_, shownTime()).pos;
    camera_.setPlanet(sun);
    earth_ = toFloat(sun);
    if (!camera_.grounded() && !first) return;
    skylight_ = skylight(s, scene_, sun);
    // The other galaxy, and once both have become one the middle of that.
    const SceneBody* other = s.bodies.size() > 1 ? scene_.find(s.bodies[1].id) : nullptr;
    if (!other) other = &scene_.earth();
    const Stand now = standUnder(toDouble(other->pos) - sun);
    if (first) {
        camera_.landAmongStars(now.up, now.ahead);
        looking_ = false;
        ++landing_;
    } else {
        camera_.ground().turn(now.up, now.ahead);
    }
    camera_.ground().watch(now.up * std::sin(kOtherAbove) + now.ahead * std::cos(kOtherAbove));
}

void Engine::updateGround() {
    if (scene_.unit.galaxies()) return updateNight(false);
    camera_.setPlanet(toDouble(scene_.earth().pos));
    if (!camera_.grounded()) return;
    const double t = shownTime(), passed = t - std::exchange(groundTime_, t);
    if (std::abs(passed) < 0.25) camera_.ground().ride(passed);  // further is a jump to another moment
    GroundView& g = camera_.ground();
    const double ball = 1.4 * std::cbrt(double(sim_->config().particleMass) / (4.189 * 0.152));
    // Over the balls, or among the mountains: halfway up from the round planet to its highest peak, see land.frag.
    const double land = builder_.staging().target.radius;
    g.setEyeHeight(tiled_ ? std::max(1.024 * land - top_, ball + 0.008) : ball + std::max(0.02, 0.6 * ball));
    const Vec3d to = overhead();
    if (dot(to, g.place()) > 0.6 * g.height()) g.watch(to);  // it may have set, or never come up
    else g.watchNothing();
}

void Engine::updateCamera(double dt) {
    std::array<gpu::Vec4f, MAX_HOLES> holes{};
    std::vector<gpu::Vec4f> bodies;
    if (sim_->settings().stars) {  // only there the picture shows how they bend light
        for (size_t k = 0; k < std::min(scene_.holes.size(), holes.size()); ++k) {
            const SceneHole& h = scene_.holes[k];
            holes[k] = {h.pos.x, h.pos.y, h.pos.z, h.horizon};
        }
        for (const SceneBody& b : scene_.bodies) bodies.push_back({b.pos.x, b.pos.y, b.pos.z, b.planetary() ? 1.0f : 0.0f});
    }
    camera_.setHoles(holes, std::move(bodies));
    if (scene_.hasEarth()) {
        camera_.setMost(scene_.mixed ? kMostDistance : Camera::kMaxDistance);
        double least = scene_.unit.galaxies() ? kLeastInGalaxy : Camera::kMinDistance;  // a planet beside stars is worth a closer look
        for (const SceneBody& b : scene_.bodies)
            if (scene_.unit.length > 1 && b.planetary() && length(camera_.goal().target - toDouble(b.pos)) < 0.3 * least) least = 2.0 * double(b.radius);
        camera_.setLeast(least);
        const std::optional<CameraSnap> asked = std::exchange(firstSnap_, std::nullopt);
        if (asked && asked != CameraSnap::Manual) snap(*asked);
        // Between the ground of a planet and a night among the stars of a galaxy there is no way that could be flown.
        if (camera_.ground().amongStars() != scene_.unit.galaxies()) camera_.cutFromGround();
        updateGround();
        const double t = shownTime(), passed = t - std::exchange(followTime_, t);
        const SceneBody& earth = scene_.earth();
        // What it follows in a scene is gone: swallowed, part of another one, or blown apart, which leaves one of no size. It goes on
        // with the one that has it, as there is nothing left to see where it is.
        const SceneBody* const led = scene_.find(followId_);
        if (scene_.mixed && snap_ == CameraSnap::Track && !(led && led->radius > 0)) {
            const SceneBody* with = nullptr;
            float nearest = 3;
            for (const SceneBody& b : scene_.bodies)
                if (const float far = length(b.pos - followPos_); far < nearest * b.radius) nearest = far / b.radius, with = &b;
            if (with) track(with->id);
            else snap(CameraSnap::Auto);
        }
        const bool unseen = !stageDirty_ && std::exchange(unseen_, false);
        if (unseen && (snap_ == CameraSnap::Track || snap_ == CameraSnap::Ground)) snap(CameraSnap::Auto);  // what it was with is gone
        else if (unseen && (snap_ == CameraSnap::Impact || snap_ == CameraSnap::Disk)) snap(snap_);
        if (autoFrame_ && !grabbing_) {
            const double k = cameraReady_ ? ease(mode_ == RunMode::Staged ? 9.0 : 1.8, dt) : 1.0;
            if (scene_.mixed) frameScene(k, passed);
            else frameAll(k);
        } else if (!autoFrame_) {
            const SceneBody* b = scene_.find(followId_);
            if (!b) {  // in a crash of two, merged or torn apart: stay with Earth
                if (snap_ == CameraSnap::Track) takeOver();
                follow(1);
                b = &earth;
            }
            if (snap_ == CameraSnap::Manual) {
                const Vec3f place = stagedPlace();
                camera_.carry(toDouble(place - stagedPos_));
                stagedPos_ = place;
            } else {
                // The middle of a body jumps as soon as another one touches it or tears off, while the matter does not. That
                // of a planet beside stars does not, and one may be so near that it has to be met.
                const Vec3f was = followPos_;
                followPos_ += b->vel * float(std::abs(passed) < (scene_.mixed ? kJump : 0.25) ? passed : 0.0);
                followPos_ += (b->pos - followPos_) * (scene_.unit.length > 1 && b->planetary() ? 1.0f : float(ease(mode_ == RunMode::Staged ? 9.0 : 1.8, dt)));
                camera_.carry(toDouble(followPos_ - was));
            }
            if (snap_ == CameraSnap::Manual && (unseen || (newScene_ && !startInSight()))) {
                if (scene_.mixed) frameScene(1.0, 0);
                else frameAll(1.0);
                cameraReady_ = false;
            }
        }
        if (std::exchange(newScene_, false)) untidy_ = namesAnew_ = true;
        if (std::exchange(newBody_, false) && !autoFrame_ && scene_.mixed && size_t(bench_.chosen) < builder_.staging().bodies.size()) {
            const SceneBody* b = scene_.find(builder_.staging().bodies[size_t(bench_.chosen)].id);
            if (b && !inPicture(*b)) frameScene(1.0, 0);  // only as far as it takes to see all, from the same side
        }
        if (!cameraReady_) {
            camera_.jumpTo(camera_.goal());
            cameraReady_ = true;
            labelMemory_ = {};  // names do not come sliding from there either
            labelGlide_ = {};
        }
        if (asked == CameraSnap::Manual) takeOver();
    }
    camera_.update(dt);
}

void Engine::fillUniforms(uint32_t index, const CameraMatrices& m) {
    gpu::FrameUniforms u{};
    u.viewProj = m.viewProj;
    u.view = m.view;
    u.camPos = {m.eye.x, m.eye.y, m.eye.z, m.projScale};
    u.camRight = {m.right.x, m.right.y, m.right.z, m.aspect};
    u.camUp = {m.up.x, m.up.y, m.up.z, m.offsetX};
    u.camForward = {m.forward.x, m.forward.y, m.forward.z, m.offsetY};
    const float w = float(renderer_->sceneWidth()), h = float(renderer_->sceneHeight());
    const float softW = float(renderer_->soft().width), softH = float(renderer_->soft().height);
    u.target = {w, h, 1.0f / w, 1.0f / h};
    u.soft = {softW, softH, 1.0f / softW, 1.0f / softH};
    u.output_ = {float(width_), float(height_), pxPerDp_, kBloom};
    const float ground = float(camera_.flight()), near = m.nearest, far = std::max(kFar, 3.0f * float(camera_.pose().distance));
    if (ground > 0) u.groundLook = {float(groundBin()), ground, std::lerp(1.0f, 0.25f, ground), 0.0f};
    if (camera_.grounded()) {
        const Vec3f up = toFloat(camera_.ground().place());
        u.ground = {up.x, up.y, up.z, float(std::max(1.5 * std::cbrt(4.19 / double(sim_->particles())), 0.035))};
        u.groundLook.x = float(groundBin());
        u.groundLook.w = float(camera_.ground().buried());
    }
    u.surface = {0.050f, 0.030f, 0.024f, 1.3f};
    if (scene_.hasEarth()) {
        const SceneBody& e = scene_.earth();
        u.planet = {e.pos.x, e.pos.y, e.pos.z, e.radius};
        u.planetVel = {e.vel.x, e.vel.y, e.vel.z, float(scene_.planetMass)};
    }
    const SceneBody* tracked = scene_.find(trackId_);
    u.roche = {scene_.roche, kRocheTube, rocheFade_, gridFade_};
    const bool wide = scene_.gridStep > 0;  // then they are drawn as lines, see paintScene()
    u.mode = {viewMode_, (overlays_ & ~uint32_t(OVERLAY_GRID | OVERLAY_ROCHE)) | (gridFade_ > 0 && !wide ? OVERLAY_GRID : 0u) |
                             (rocheFade_ > 0 && !wide ? OVERLAY_ROCHE : 0u) | (skinReady_ ? LOOK_LIQUID : 0u) |
                             (cutOpen_ ? LOOK_CUT : 0u) | (tiled_ ? LOOK_WORLDS : 0u) | (sunlight_ ? LOOK_SUN : 0u),
              sim_->particles(), tracked && tracked->kind != ClumpKind::Earth ? tracked->slot : 0u};
    u.range = {near, far, 1.0f / std::log(far / near), float(pacer_.shown())};
    u.replay = {0, 0, sim_->config().particleMass, sim_->config().eta};
    for (size_t k = 0; k < WORLDS; ++k) {
        const Vec3d axis = k < placed_.size() ? placed_[k] : Vec3d{};
        const double turned = k < 2 ? turned_[k] : 0;  // planets of a scene stand still
        u.turned[k] = {float(axis.x), float(axis.y), float(std::sin(turned)), float(std::cos(turned))};
    }
    lookAtPlanets(u);
    if (mode_ == RunMode::Replay) {
        const Recorder::Bracket k = recorder_.bracket(playhead_);
        u.replay.x = float(k.fraction);
        u.replay.y = float(k.duration);
        u.mode.y |= uint32_t(recorder_[k.a].fronts) << SHOWN_FRONTS_A | uint32_t(recorder_[k.b].fronts) << SHOWN_FRONTS_B;
        for (size_t i = 0; i < std::min(scene_.holes.size(), size_t(MAX_HOLES)); ++i) {
            const SceneHole& h = scene_.holes[i];
            u.gulp[i] = {h.pos.x, h.pos.y, h.pos.z, h.reach};
        }
        easingRun_ = 0;
    } else {
        // New results blend in over one cycle, unless the previous frame showed something else.
        const bool same = easingRun_ == runId_ && mode_ != RunMode::Staged;
        u.replay.x = !same ? 1.0f : mode_ == RunMode::Running ? float(pacer_.fresh()) : 0.0f;
        easingRun_ = runId_;
    }
    // A cut shows the core as it is. The skin still needs it as a layer of its own, or rock and iron would run together.
    const float shine = cutOpen_ ? (skinReady_ ? 1e-3f : 0.0f) : viewMode_ == VIEW_VELOCITY || ground >= 1 ? 0.0f : kCoreShine * (1 - ground);  // from the ground rock is rock
    u.quality = {std::clamp(16000.0f / float(sim_->particles()), 0.25f, 1.0f), glow(),
                 std::min(softness_ * 2.0f, 1.0f), shine};

    // Nothing before the first blast is a front.
    const bool hit = mode_ != RunMode::Staged && !blasts_.empty() && blasts_.front().time < shownTime(), stars = sim_->settings().stars;
    const bool shocks = hit && !stars && overlays_ & OVERLAY_SHOCKS;  // gas shows its own: it lights up where it is hit
    double dazzle = 0;
    for (const Blast& b : blasts_)
        if (const double age = shownTime() - b.time; age > 0)
            dazzle += frontStrength(b.power) * std::min(age / 0.03, 1.0) * std::exp(-age / kDazzled);
    u.shock = {shocks ? 1.0f : 0.0f, hit && !stars && shockInside_ ? 0.9f : shocks ? 9.0f : 0.0f, 0.02f,
               shocks ? float(1.0 / (1.0 + 1.5 * dazzle)) : 1.0f};
    // What the first blast threw up comes down again. By then the eye is used to the dark, and the sun has gone round.
    if (debrisRain_ && hit && !stars) {
        // While something plunges into Earth, that is what comes down. Rock has to go up before it falls back.
        const double first = shownTime() - blasts_.front().time;
        double calm = smoothstep(FALLS_BACK, 2 * FALLS_BACK, first);
        for (const Blast& b : blasts_) {
            const double age = shownTime() - b.time, strength = std::min(frontStrength(b.power), 1.0);
            if (age <= 0) break;
            calm *= 1 - strength * std::min(age / 0.03, 1.0) * (1 - smoothstep(FALLS_BACK, 2 * FALLS_BACK, age));
            if (strength > 0.3) u.rain.w = std::exchange(u.rain.y, float(age));
        }
        u.rain.x = float(calm);
        u.rain.z = float(smoothstep(FALLS_BACK, 2 * FALLS_BACK, first)) * (1 - ground);
    }
    const Sunlight sun = sunlight(m, toFloat(builder_.staging().approach.contactPos), ground, u.rain.z, sunlight_);
    u.sun = {sun.from.x, sun.from.y, sun.from.z, 1.0f};
    u.sunRight = {sun.right.x, sun.right.y, sun.right.z, 0};
    u.sunUp = {sun.up.x, sun.up.y, sun.up.z, 0};
    // Data views color every single particle. On small worlds nothing ever boils.
    const bool untouched = mode_ == RunMode::Staged || (!blasts_.empty() && !hit);
    const bool clouds = vapor_ && !untouched && !sim_->settings().small && !stars && !galactic_ && viewMode_ == VIEW_THERMAL;
    // Cells in the face of a cut lie side by side.
    u.worlds.y = !untouched && !cutOpen_;
    // The way through the cloud ends at the balls, so they are drawn even where nothing of them is left to see.
    if (clouds) u.quality.y = std::min(u.quality.y, 0.999f);
    const bool flares = shocks || u.rain.x > 0 || clouds;
    if (u.quality.y < 1 && (ground > 0 || flares)) u.lamps = {flares ? 1.0f : ground, std::lerp(48.0f, float(MAX_LAMPS), ground), 0, 0};
    u.lamps.z = float(tumble_);
    // It is spanned around the middle of a planet: what a black hole has drawn out into a string is no such thing.
    if (sea_ && !untouched && !sim_->settings().small && sim_->settings().holes.empty() && tiled_ && u.quality.y < 1) {
        // One raft for each patch this wide, carried by one of the particles there.
        const float apart = u.world[0].z;
        float ground = 0;  // of all planets together, in squares of Earth's radius: the rafts are as large as there may be of them
        for (uint32_t k = 0; k < u.worlds.x; ++k) ground += u.world[k].x * u.world[k].x;
        const float raft = kRaft * std::max(1.0f, std::sqrt(ground / kRaftGround));
        u.sea = {1.0f, std::min(0.8f * (apart * apart) / (raft * raft), 1.0f), raft, 0.0f};
    }
    if (clouds) {
        u.vapor = {1.0f, kVaporDense, kVaporDust, 0.0f};
        swirls(shownTime(), u.swirl);
    }
    int shell = 0;
    if (escapeFade_ > 0 && !scene_.mixed) {
        u.shell[shell] = {u.planet.x, u.planet.y, u.planet.z, escapeRadius()};
        u.shellColor[shell++] = {0.07f * escapeFade_, 0.12f * escapeFade_, 0.24f * escapeFade_, 5.0f};
    }
    for (auto b = blasts_.rbegin(); shocks && b != blasts_.rend() && shell < MAX_SHELLS; ++b) {
        const double age = shownTime() - b->time;
        if (age <= 0) continue;
        if (age > kBlastLife) break;
        const double strength = frontStrength(b->power);
        const float jet = float(1.4 * strength * std::min(age / 0.04, 1.0) * std::exp(-age / 0.38) * (1.0 - age / kBlastLife));
        u.shell[shell] = {b->center.x, b->center.y, b->center.z, float(kBlastBegins + kBlastSpeed * age)};
        (&u.flash[shell / 4].x)[shell % 4] = float(3.0 * strength * std::min(age / 0.02, 1.0) * std::exp(-age / 0.10));
        // The two bodies touch in a plane that faces Earth's center. In the very center any plane does.
        const Vec3f up = b->center - scene_.earth().pos;
        const float sum = std::abs(up.x) + std::abs(up.y) + std::abs(up.z);
        Vec3f o = up * (sum > 1e-6f ? 1.0f / sum : 0.0f);
        if (o.z < 0) o = {std::copysign(1 - std::abs(o.y), o.x), std::copysign(1 - std::abs(o.x), o.y), 0};
        u.shellColor[shell++] = {jet, o.x, o.y, -1.0f};
    }
    const Palette& pal = palette();
    std::copy(pal.material.begin(), pal.material.end(), u.materialColor);
    std::copy(pal.others.begin(), pal.others.end(), u.materialColor + pal.material.size());
    if (builder_.staging().solid().size() > 2)  // their cores have one color, as the legend says
        for (size_t k = 1; k < FITS; k += 2) u.materialColor[k] = pal.material[1];
    std::copy(pal.phase.begin(), pal.phase.end(), u.phaseColor);
    if (scene_.mixed) u.gas.z = float(topSpeed());
    if (stars) lookIntoSpace(u, m);
    if (galactic_) lookAtGalaxies(u, {builder_.staging(), scene_, pxPerDp_, device_.pointMost(), renderer_->dustHeight(), topSpeed(), softness_, float(camera_.flight()),
                                       toFloat(camera_.ground().place()), toFloat(camera_.ground().ahead()), skylight_, earth_});
    *renderer_->inputs(index).uniforms = u;
}

// About the fastest that anything in a scene is going to be: the bright end of the colors for speed.
double Engine::topSpeed() const {
    const Staging& s = builder_.staging();
    if (s.params.galaxies() && s.forecast.first.a >= 0) return s.forecast.first.speed;  // each has a part of that, and its stars go around it
    double top = std::max(s.escapeSpeed, s.forecast.first.a >= 0 ? s.forecast.first.speed : 0.0);
    for (const BodyState* b : s.solid()) top = std::max({top, std::sqrt(2 * b->mass / b->radius), length(b->vel)});
    return top;
}

// How wide the particles of the thinnest star are where it is as dense as on average.
double Engine::looseness() const {
    double loose = 0;
    for (const BodyState* b : builder_.staging().solid())
        if (b->type == BodyType::Star) loose = std::max(loose, sim_->config().eta * std::cbrt(4.19 * sim_->config().particleMass / b->mass) * b->radius);
    return loose;
}

// A scene with stars: how its gas lets light through, its black holes and the sky.
void Engine::lookIntoSpace(gpu::FrameUniforms& u, const CameraMatrices& view) const {
    const Staging& s = builder_.staging();
    const units::Unit unit = scene_.unit;
    const double meter = 1.0 / (unit.length * units::kEarthRadiusM), m = sim_->config().particleMass, loose = looseness();
    const std::vector<const BodyState*> solid = s.solid();
    u.mode.x = viewMode_ == VIEW_PHASE ? VIEW_THERMAL : viewMode_;  // all of it is plasma
    u.mode.y |= LOOK_SPACE;
    markStars(u);
    u.gas = {float(kGasDims * units::kEarthMassKg * unit.mass() * meter * meter), float(kGasDense * loose * loose / m),
             u.gas.z, 0};
    // The outside of a star says how it lies in space. What makes it look like a star stays until that is gone.
    size_t stars = 0;
    uint32_t first = 0;
    for (size_t place = 0; place < solid.size() && stars < MAX_STARS; first += solid[place++]->particles) {
        const BodyState& was = *solid[place];
        const SceneBody* is = scene_.find(was.id);  // none once another body has taken it in
        const Vec3f at = is ? is->pos : scene_.bodies.empty() ? Vec3f{} : scene_.bodies.front().pos;
        const uint32_t outside = was.particles - was.particles / 8 * 7;
        const Vec4f color = gasColor(11000.0 * std::sqrt(was.mass * unit.mass() / units::kSunEarths));
        const double bright = is && is->kind == ClumpKind::Star ? std::min(std::cbrt(is->massLunar * units::kLunarMass / was.mass), 1.3) / std::max(is->radius / was.radius, 1.0) : 0.0;
        u.star[stars] = {at.x, at.y, at.z, float(was.radius)};
        u.starLook[stars] = {1.0f, float(place), place < rims_.size() ? rims_[place] : 0.9f,
                             float(std::pow(was.mass * unit.mass() / units::kSunEarths, 3.5) * std::min(bright, 1.0))};
        u.starColor[stars] = {color.x, color.y, color.z, float(bright)};
        u.starFrom[stars++] = {first + was.particles - outside, outside, 0, 0};
    }
    // Stars boil before the start as well, and go on from there. At a pace that no eye can follow the cells run into each
    // other.
    const double age = shownTime() + boiled_;
    const bool goes = mode_ == RunMode::Running || playing_;
    u.space = {u.mode.x == VIEW_THERMAL ? 1.0f : 0.35f, float(age), float(stars), goes ? float(smoothstep(2.0, 10.0, hurry_)) : 0.0f};
    // The light meets them one after the other.
    const Vec3f ahead = view.forward;
    std::vector<const SceneBody*> planets;
    for (const SceneBody& b : scene_.bodies) if (b.planetary() && planets.size() < MAX_POINTS) planets.push_back(&b);
    std::sort(planets.begin(), planets.end(), [&](const SceneBody* a, const SceneBody* b) { return dot(a->pos - b->pos, ahead) < 0; });
    u.gas.w = float(planets.size());
    for (size_t k = 0; k < planets.size(); ++k) {
        const SceneBody& b = *planets[k];
        const double earths = b.massLunar * units::kLunarMass * unit.mass();
        const Tides tides = tidesOn(scene_, b);
        const float drawn = drawnRadius(view, scene_, b, pxPerDp_);
        u.globe[k] = {b.pos.x, b.pos.y, b.pos.z, drawn / std::cbrt(tides.longer)};
        u.globeLook[k] = {b.radius / drawn, float(earths), float(b.id), tides.done};
        u.globeLong[k] = {tides.along.x, tides.along.y, tides.along.z, tides.longer};
    }
    std::vector<SceneHole> holes = scene_.holes;
    std::sort(holes.begin(), holes.end(), [&](const SceneHole& a, const SceneHole& b) { return dot(a.pos - b.pos, ahead) < 0; });
    for (size_t k = 0; k < std::min(holes.size(), size_t(MAX_HOLES)); ++k) {
        const SceneHole& h = holes[k];
        const Vec3f axis = h.disc.axis * std::max(h.disc.end, 1.0f);
        u.hole[k] = {h.pos.x, h.pos.y, h.pos.z, h.horizon};
        u.holeDisc[k] = {axis.x, axis.y, axis.z, h.disc.glow};
    }
}

void Engine::lookAtPlanets(gpu::FrameUniforms& u) const {
    const std::vector<const BodyState*> bodies = builder_.staging().solid();
    u.worlds.x = uint32_t(std::min(bodies.size(), size_t(WORLDS)));
    uint32_t first = 0;
    for (uint32_t k = 0; k < u.worlds.x; ++k) {
        const BodyState& b = *bodies[k];
        const double turned = k > 1 ? 0 : mode_ == RunMode::Staged ? turned_[k] : launched_[k] + b.spin * shownTime();
        u.world[k] = {float(b.radius), float(b.coreRadius), float(b.radius * std::cbrt(4.19 / std::max(double(b.particles), 1.0))),
                      float(std::remainder(turned, 2 * kPi))};
        const double wide = b.equator() / b.radius;
        u.bulge[k] = {float(wide), float(1 / (wide * wide)), 0, 0};
        // The outer part of either layer says how a planet lies in space, or all of it if that is little.
        const auto outer = [](uint32_t n) { return std::max(n * 2 / 5, std::min(n, 64u)); };
        const uint32_t iron = b.coreParticles, rock = b.particles - iron, outerIron = outer(iron), outerRock = outer(rock);
        u.fitFrom[k] = {first + iron - outerIron, outerIron, first + b.particles - outerRock, outerRock};
        first += b.particles;
    }
    for (int k = 0; k < FITS; ++k) {
        u.net[k] = {net_.of[k].firstKnot, net_.of[k].knots, net_.of[k].firstCorner, net_.of[k].cells};
        u.homeHeat[k] = homeHeat_[k];
    }
    const bool cold = sim_->settings().small;  // for too long to have kept air or lava
    u.light = sunlight_ ? gpu::Vec4f{2.7f, 0.07f, cold ? 0.0f : 1.0f, 0.0f} : gpu::Vec4f{1.9f, 0.30f, 0.0f, 0.0f};
    u.light.w = cold ? 0.0f : 1.0f;
}

float Engine::escapeRadius() const {
    if (scene_.mixed) return 0;  // nobody there could tell from where
    const double speed = escapeSpeed(scene_.unit);
    return float(2.0 * scene_.planetMass / (speed * speed));
}

Renderer::Counts Engine::paintOverlays(uint32_t index, const CameraMatrices& m, double dt) {
    const Renderer::SlotInputs in = renderer_->inputs(index);
    DrawList d;
    d.begin(in.lines, in.glyphs, m, pxPerDp_);
    ScenePaint p{scene_};
    p.overlays = overlays_;
    p.grid = gridFade_;
    p.ring = rocheFade_;
    p.staging = mode_ == RunMode::Staged ? &builder_.staging() : nullptr;
    p.aiming = aiming_;
    p.sling = sling_;
    p.pulling = grabbing_ && dragged_ && aimTool_ == AimTool::Pull;
    if (building()) {
        p.building = true;
        p.chosen = bench_.chosen;
        p.arrow = bench_.arrow(m, pxPerDp_, params_);
        p.pulling = bench_.pulls();
    }
    p.history = mode_ == RunMode::Staged ? nullptr : &recorder_;
    p.trackId = trackId_;
    p.escapeRadius = escapeRadius();
    p.grounded = camera_.flight() >= 1;
    if (galactic_ && camera_.flight() > 0) {  // lines from here to there would lie across mountains
        p.overlays &= OVERLAY_LABELS;
        p.grid = p.ring = 0;
        p.staging = nullptr;
        p.building = p.pulling = false;
        p.arrow.reset();
        p.up = toFloat(camera_.ground().place());
        p.home = scene_.bodies.size() > 1 ? builder_.staging().bodies[0].id : 0;
    }
    p.labelMemory = &labelMemory_;
    p.labelGlide = &labelGlide_;
    p.seconds = float(dt);
    p.tidy = untidy_ && calm_ > kRest;
    if (p.tidy) {  // not before there is a picture in which they can do so
        untidy_ = false;
        if (std::exchange(namesAnew_, false)) labelMemory_ = {};  // where those of the last scene were does not count
    }
    paintScene(d, p);
    return {d.lineCount(), d.glyphCount(), true};
}

void Engine::setViewMode(uint32_t mode) { viewMode_ = std::min(mode, uint32_t(VIEW_PHASE)); }
void Engine::setOverlays(uint32_t mask) {
    overlays_ = mask;
    untidy_ = true;  // names that come back look for their places
}

void Engine::setSoftness(float softness) { softness_ = std::clamp(softness, 0.0f, 1.0f); }

// How much of the balls has dissolved into glow. The start of the softness range only lets them shine.
float Engine::glow() const {
    if (sim_->settings().stars || sim_->settings().galaxies.gas) return 1;  // gas has no surface that could be hard
    return std::sin(std::clamp((softness_ - 0.2f) / 0.8f, 0.0f, 1.0f) * float(kPi) * 0.5f);
}
void Engine::setLiquidSkin(bool on) { liquidSkin_ = on; }
void Engine::setCutOpen(bool on) { cutOpen_ = on; }
void Engine::setShockInside(bool on) { shockInside_ = on; }
void Engine::setFullSharpness(bool on) { fullSharpness_ = on; }
void Engine::setDebrisRain(bool on) { debrisRain_ = on; }
void Engine::setWorlds(bool on) { worlds_ = on; }
void Engine::setSunlight(bool on) { sunlight_ = on; }
void Engine::setVapor(bool on) { vapor_ = on; }
void Engine::setSea(bool on) { sea_ = on; }
void Engine::setInsets(float l, float t, float r, float b, float cornerX, float cornerY) {
    camera_.setInsets(l, t, r, b, cornerX, cornerY);
}
void Engine::setNames(float left, float bottom) { camera_.setNames(left, bottom); }
void Engine::setPxPerDp(float pxPerDp) { pxPerDp_ = pxPerDp; }

// --- Camera and touch -----------------------------------------------------------------------------

void Engine::follow(uint32_t id) {
    followId_ = id;
    if (const SceneBody* b = scene_.find(id)) followPos_ = b->pos;
}

// From here on only fingers move the camera. It stands still in space, whatever falls together or flies apart there. Only
// before a start it stays beside Earth, which the sliders move.
void Engine::takeOver() {
    if (snap_ == CameraSnap::Manual) return;
    snap_ = CameraSnap::Manual;
    trackId_ = 0;
    autoFrame_ = false;
    stagedPos_ = stagedPlace();
    camera_.leaveGround();
    camera_.hold();
}

// What the camera stays beside until the start: Earth, or the middle of a scene.
Vec3f Engine::stagedPlace() const { return scene_.mixed ? Vec3f{} : toFloat(builder_.staging().target.pos); }

// The ring around a black hole that is drawn before the start, see outlook() in scene.cpp.
double tornWithin(const Staging& s, const BodyState& hole) {
    const Meeting& m = s.forecast.first;
    return m.a >= 0 && (&s.bodies[size_t(m.a)] == &hole || &s.bodies[size_t(m.b)] == &hole) ? s.contactDistance : 0;
}

namespace {

// How near the first body that comes by a black hole gets to it.
double closestTo(const Staging& s, uint32_t hole) {
    const Meeting& m = s.forecast.first;
    return m.a >= 0 && (s.bodies[size_t(m.a)].id == hole || s.bodies[size_t(m.b)].id == hole) ? m.distance : 0;
}

// What a picture of a scene takes in.
struct Shot {
    Vec3d center;
    double radius = 0;
};

// A scene before its start, with the ways that its bodies will take.
struct Outlook {
    const Staging& s;
    std::optional<Vec3f> tip;  // of the arrow of the chosen body
    // Tells of every place that has to be in the picture, and of how much there is around it.
    template <class Take>
    void each(const Take& take) const {
        for (const BodyState& b : s.bodies) take(b.pos, b.type == BodyType::Hole ? std::max(3.0 * kShadow * b.radius, tornWithin(s, b)) : b.radius);
        if (tip) take(toDouble(*tip), 0);
        if (s.forecast.first.a >= 0)
            for (size_t i = 0; i < s.bodies.size(); ++i)
                for (const Vec3f& at : s.forecast.way(i, s.forecast.first.time)) take(toDouble(at), 0);
    }
};

Shot tightly(const Outlook& before, double least) {
    Vec3d lo = before.s.bodies.front().pos, hi = lo;
    before.each([&](const Vec3d& p, double r) {
        lo = {std::min(lo.x, p.x - r), std::min(lo.y, p.y - r), std::min(lo.z, p.z - r)};
        hi = {std::max(hi.x, p.x + r), std::max(hi.y, p.y + r), std::max(hi.z, p.z + r)};
    });
    return {(lo + hi) * 0.5, std::max(0.55 * length(hi - lo), 1.6 * least)};
}

// Below, `ago` is how long before the shown moment, if everything had gone straight since then.
template <class Thing>
Vec3d placeOf(const Thing& x, double ago) { return toDouble(x.pos) - toDouble(x.vel) * ago; }
// How far around a black hole there is something to see: its bent sky, and its disc once that has grown.
double seenAround(const SceneHole& h) { return std::max(3.0 * kShadow, 0.8 * h.disc.end) * h.horizon; }

// The matter of a scene, and a black hole or a planet beside stars as soon as that comes near: both are in the picture when
// they are closest.
Shot closely(const Scene& scene, const Staging& s, bool stars, double least, double ago) {
    // The tails of galaxies may reach out of the picture: what they were drawn from would be small in it.
    const double room = s.params.galaxies() ? kRoomOfGalaxies : kRoom;
    Shot shot{toDouble(scene.middle) - toDouble(scene.drift) * ago, std::max(room * double(scene.extent), 1.6 * least)};
    const auto take = [&](const Vec3d& at, double own, double room) {
        const Vec3d to = at - shot.center;
        const double d = length(to), close = shot.radius + room, share = 1 - smoothstep(close, kComing * close, d);
        if (share <= 0 || d + own <= shot.radius) return;
        // As many times as wide in every moment, so that it does not start with a jolt. The matter stays at the edge.
        const double wide = shot.radius * std::pow(std::max(own, 0.5 * (d + shot.radius + own)) / shot.radius, share);
        shot.center += to * std::min((wide - shot.radius) / std::max(d, 1e-9), 1.0);
        shot.radius = wide;
    };
    for (const SceneHole& h : scene.holes)
        take(placeOf(h, ago), seenAround(h), std::max({kClose * least, 12.0 * h.horizon, 1.1 * closestTo(s, h.id)}));
    if (stars)  // its planets are none of its matter
        for (const SceneBody& b : scene.bodies)
            if (b.kind == ClumpKind::Planet) take(placeOf(b, ago), least, kClose * least);
    return shot;
}

// All bodies, around their center of mass, so that it stands still while they circle each other. One that gets far away from
// the main one is left alone.
Shot fromAfar(const Scene& scene, const Staging& s, double least, double ago) {
    double size = 0;  // of the scene at its start
    for (const BodyState& b : s.bodies) size = std::max(size, length(b.pos) + b.radius);
    const Vec3d main = placeOf(scene.earth(), ago), middle = toDouble(scene.middle) - toDouble(scene.drift) * ago;
    const auto stays = [&](const Vec3d& p) { return 1 - smoothstep(kStays * size, 2 * kStays * size, length(p - main)); };
    Shot shot;
    double mass = 0, together = 1;
    for (const SceneBody& b : scene.bodies) {
        if (b.kind == ClumpKind::Clump) continue;
        const Vec3d p = placeOf(b, ago);
        const double share = stays(p), m = b.massLunar * share;
        shot.center += p * m;
        mass += m;
        if (b.kind != ClumpKind::Hole) together = std::min(together, share);
    }
    shot.center = mass > 0 ? shot.center / mass : middle;
    const auto take = [&](const Vec3d& p, double own, double share) { shot.radius = std::max(shot.radius, share * (length(p - shot.center) + own)); };
    double known = 1e-9;  // as far as its whole bodies reach from the middle of its matter
    for (const SceneBody& b : scene.bodies)
        if (b.kind == ClumpKind::Star || b.kind == ClumpKind::Planet) {
            const Vec3d p = placeOf(b, ago);
            take(p, b.radius, stays(p));
            known = std::max(known, stays(p) * (length(p - middle) + b.radius));
        }
    for (const SceneHole& h : scene.holes) take(placeOf(h, ago), seenAround(h), stays(placeOf(h, ago)));
    take(middle, kRoom * scene.extent, together * smoothstep(1.0, 1.25, scene.extent / known));  // what is torn and lies further out
    shot.radius = std::max(kMargin * shot.radius, std::max(1.6 * least, kNever * size));
    return shot;
}

}  // namespace

// All of a scene before its start. Two bodies that meet are then looked at closely, in all other scenes the picture shows
// what is around them as well.
void Engine::frameScene(double k, double passed) {
    const Staging& s = builder_.staging();
    double least = 0;  // the radius of its widest star or planet
    for (const BodyState* b : s.solid()) least = std::max(least, b->radius);
    const bool two = s.bodies.size() == 2 && s.forecast.first.a >= 0;
    const auto shot = [&](double ago) {
        return two ? closely(scene_, s, sim_->settings().stars, least, ago) : fromAfar(scene_, s, least, ago);
    };
    Shot now = shot(0);
    if (mode_ == RunMode::Staged) {
        const std::optional<Bench::Arrow> a = building() ? bench_.arrow(camera_.matrices(), pxPerDp_, params_) : std::nullopt;
        const Outlook before{s, a ? std::optional(a->tip) : std::nullopt};
        if (two) now = tightly(before, least);
        else before.each([&](const Vec3d& p, double r) { now.radius = std::max(now.radius, kMargin * (length(p - now.center) + r)); });
    }
    if (std::abs(passed) >= kJump) {
        k = 1;  // another moment
    } else if (mode_ != RunMode::Staged) {
        // It goes along with what everything does by itself, so nothing is too fast for it. Only news it takes up gently. A
        // picture that is wider than it has to be waits until what grows needs the room, and a narrow one for what shrinks.
        const Shot before = shot(passed);
        const double grown = std::log(now.radius / before.radius), over = std::log(autoRadius_ / before.radius);
        const double farther = std::exp(grown * (grown * over > 0 ? 1 - smoothstep(0.0, kWaits, std::abs(over)) : 1.0));
        autoCenter_ += now.center - before.center;
        autoRadius_ *= farther;
        camera_.carry(now.center - before.center, farther);
    }
    autoCenter_ += (now.center - autoCenter_) * k;
    autoRadius_ += (now.radius - autoRadius_) * k;
    camera_.setGoalTarget(autoCenter_);
    camera_.setGoalDistance(camera_.framingDistance(autoRadius_));
}

// Aims at a sphere around Earth and Theia while they are apart, later around the debris that matters.
void Engine::frameAll(double k) {
    const SceneBody& earth = scene_.earth();
    Vec3d center = toDouble(earth.pos);
    double radius = earth.radius;
    const SceneBody* theia = nullptr;
    for (const SceneBody& b : scene_.bodies) {
        if (b.kind == ClumpKind::Impactor && b.distance < 16.0) theia = &b;
        if (b.kind != ClumpKind::Earth && b.massLunar > 0.25 && b.distance < 12.0)
            radius = std::max(radius, b.distance + b.radius);
    }
    if (theia && radius > earth.radius) {
        const Vec3d to = toDouble(theia->pos - earth.pos);
        const double d = length(to);
        radius = 0.5 * (d + earth.radius + theia->radius);
        center += to * ((radius - earth.radius) / std::max(d, 1e-9));
    } else {
        radius = std::max(radius, double(scene_.extent));
    }
    radius = std::clamp(radius * 1.08, 2.4, 13.0);
    autoCenter_ += (center - autoCenter_) * k;
    autoRadius_ += (radius - autoRadius_) * k;
    camera_.setGoalTarget(autoCenter_);
    camera_.setGoalDistance(camera_.framingDistance(autoRadius_));
}

bool Engine::planetInSight() const {
    const CameraMatrices m = camera_.matrices();
    for (const SceneBody& b : scene_.bodies) {
        float x, y, depth;
        if ((b.kind != ClumpKind::Earth && b.kind != ClumpKind::Impactor && !scene_.mixed) || !m.project(b.pos, x, y, depth)) continue;
        const float reach = b.radius / m.pixelSize(depth);
        if (x > -reach && x < m.width + reach && y > -reach && y < m.height + reach) return true;
    }
    return false;
}

// Whether the next start is seen from where fingers have left the camera. Planets are as large as before, so one of them is enough: with
// none it would be a black screen. A scene has often come together by then and begins much wider than that. There all of it has to be in
// the picture, or as much as somebody wanted who had come closer before the last start and has not touched the camera since.
bool Engine::startInSight() const {
    if (!scene_.mixed) return planetInSight();
    const CameraPose& here = camera_.goal();
    if (closeUp_ && length(here.target - closeUp_->target) < 1e-3 * here.distance && std::abs(here.distance / closeUp_->distance - 1) < 1e-3 &&
        std::abs(std::remainder(here.yaw - closeUp_->yaw, 2 * kPi)) < 1e-3 && std::abs(here.pitch - closeUp_->pitch) < 1e-3)
        return planetInSight();
    return std::all_of(scene_.bodies.begin(), scene_.bodies.end(), [this](const SceneBody& b) { return inPicture(b); });
}

// Whether the middle of a body lies in the part that no panel covers.
bool Engine::inPicture(const SceneBody& b) const {
    const CameraMatrices m = camera_.matrices();
    float x, y, depth;
    return m.project(b.pos, x, y, depth) && x > m.freeL && x < m.freeR && y > m.freeT && y < m.freeB && (x > m.cornerX || y > m.cornerY) &&
           (x < m.namesX || y > m.namesY);
}

void Engine::snap(CameraSnap s) {
    if (!scene_.hasEarth()) {
        firstSnap_ = s;
        return;
    }
    if (s == CameraSnap::Manual) return takeOver();
    if (s == CameraSnap::Ground && scene_.mixed && !scene_.unit.galaxies()) return;  // on which of them?
    if (s == CameraSnap::Track) {
        uint32_t id = trackId_;
        if (!scene_.find(id) || id <= 1) {
            id = 0;
            for (const SceneBody& b : scene_.bodies)  // Earth comes first, then by mass
                if (b.id != 1 && !id) id = b.id;
            if (!id && scene_.mixed) id = 1;
        }
        if (id) track(id);
        return;
    }
    snap_ = s;
    trackId_ = 0;
    autoFrame_ = s == CameraSnap::Auto || s == CameraSnap::Top || s == CameraSnap::Edge || s == CameraSnap::Tilt;
    follow(1);
    if (s == CameraSnap::Ground) {
        if (scene_.unit.galaxies()) return updateNight(true);
        stand();
        looking_ = true;
        ++landing_;
        return;
    }
    camera_.leaveGround();
    CameraPose p = camera_.goal();
    const Vec3f earth = scene_.hasEarth() ? scene_.earth().pos : Vec3f{};
    switch (s) {
        case CameraSnap::Top: p.yaw = -0.5 * kPi; p.pitch = 0.5 * kPi; break;
        case CameraSnap::Edge: p.yaw = -0.5 * kPi; p.pitch = 0.03; break;
        case CameraSnap::Tilt: p.yaw = CameraPose{}.yaw; p.pitch = CameraPose{}.pitch; break;
        case CameraSnap::Impact: {
            const Staging& st = builder_.staging();
            // The point of first contact on Earth's surface, or the collision closest to the shown moment.
            Vec3f at = earth + toFloat(st.approach.contactPos) * float(st.target.radius / st.contactDistance);
            double nearest = 1e30;
            if (mode_ != RunMode::Staged)
                for (const ImpactEvent& e : bookmarks_)
                    if (std::abs(e.time - shownTime()) < nearest) {
                        nearest = std::abs(e.time - shownTime());
                        at = e.position;
                    }
            double wide = 1.25;
            if (scene_.mixed) {
                const Meeting& m = st.forecast.first;
                if (nearest == 1e30) at = m.a < 0 ? scene_.middle : toFloat(m.at);
                for (const BodyState* b : st.solid()) wide = std::max(wide, st.params.galaxies() ? b->radius + 0.6 * m.distance : 1.25 * b->radius);
                if (m.a >= 0) wide = std::max(wide, 0.7 * m.distance);
            }
            p.target = toDouble(at);
            p.distance = camera_.framingDistance(wide);
            p.pitch = std::clamp(p.pitch, 0.25, 0.8);
            break;
        }
        case CameraSnap::Disk:
            p.target = toDouble(earth);
            p.distance = camera_.framingDistance(!scene_.mixed ? std::clamp(2.4 * double(scene_.roche), 5.5, 9.0)
                                                               : std::max(4.0 * double(scene_.earth().radius), 0.35 * double(scene_.roche)));
            p.pitch = 0.32;
            break;
        default: break;
    }
    camera_.moveTo(p);
}

void Engine::track(uint32_t id) {
    const SceneBody* b = scene_.find(id);
    if (!id || !b) {
        trackId_ = 0;
        if (snap_ == CameraSnap::Track) takeOver();
        return;
    }
    trackId_ = id;
    snap_ = CameraSnap::Track;
    autoFrame_ = false;
    follow(id);
    camera_.leaveGround();
    CameraPose p = camera_.goal();
    p.target = toDouble(b->pos);
    const bool alone = scene_.unit.length > 1 && b->planetary();
    p.distance = camera_.framingDistance(std::max(3.2 * double(b->radius), alone ? 0.0 : 0.8));
    // It comes to a planet beside a star where most of the day is seen, and some of the night.
    double most = 0, noon = 0;
    for (const SceneBody& o : scene_.bodies) {
        const Vec3f to = o.pos - b->pos;
        const double light = alone && o.kind == ClumpKind::Star ? std::pow(o.massLunar, 3.5) / double(dot(to, to)) : 0.0;
        if (light > most) most = light, noon = std::atan2(double(to.y), double(to.x));
    }
    const double from = std::remainder(p.yaw - noon, 2 * kPi);
    if (most > 0) p.yaw = noon + std::copysign(std::clamp(std::abs(from), 0.8, 1.2), from);
    camera_.moveTo(p);
}

void Engine::pinch(float scale, float dx, float dy) {
    if (grabbing_ || !cameraReady_) return;
    if (snap_ != CameraSnap::Track && snap_ != CameraSnap::Ground) takeOver();
    camera_.zoom(scale);
    camera_.pan(dx, dy);
}

void Engine::setAiming(bool on) {
    aiming_ = on;
    grabbing_ = false;
}

// The point under the finger, on the plane through the impactor that aiming works in.
bool Engine::aimPoint(float x, float y, Vec3f& out) const {
    const CameraMatrices m = camera_.matrices();
    const Vec3f ray = m.rayThrough(x, y);
    // Seen edge-on the orbital plane is only a line, so aim across the screen there.
    const Vec3f normal = aimPlane_ == AimPlane::Orbital && std::abs(ray.z) > 0.12f ? Vec3f{0, 0, 1} : m.forward;
    const float t = dot(toFloat(builder_.staging().impactor.pos) - m.eye, normal) / dot(ray, normal);
    if (!(t > 0.0f)) return false;
    out = m.eye + ray * t;
    return true;
}

void Engine::setBuilding(bool on) {
    bench_.open = on;
    if (on) return;
    bench_.letGo();
    bench_.chosen = -1;
}

void Engine::choose(int body) {
    bench_.letGo();
    bench_.chosen = body >= 0 && size_t(body) < params_.bodies.size() ? body : -1;
    lastPublish_ = kNever;
}

void Engine::edited(const Vec3d& shift) {
    camera_.carry(shift);
    autoCenter_ += shift;
    stageDirty_ = true;
    lastEdit_ = now_;
    lastPublish_ = kNever;
}

void Engine::addBody(BodyType type) {
    if (mode_ != RunMode::Staged || launchPending_ || params_.galaxies()) return;
    const bool stars = params_.stars();
    if (!theia::addBody(params_, type)) return;
    edited({});
    choose(int(params_.bodies.size()) - 1);
    newBody_ = true;
    if (stars != params_.stars()) otherUnit();
}

void Engine::removeBody() {
    if (!building() || bench_.chosen < 0) return;
    const bool stars = params_.stars();
    if (!theia::removeBody(params_, size_t(bench_.chosen))) return;
    edited({});
    choose(-1);
    if (stars != params_.stars()) otherUnit();
}

// All bodies have found new places. What was left and right does not count any more, nor how far off the camera was.
void Engine::otherUnit() {
    snap(CameraSnap::Auto);
    cameraReady_ = false;
}

void Engine::weighBody(float mass) {
    if (building() && bench_.chosen >= 0) edited(bench_.weigh(params_, mass));
}

void Engine::setWay(Way way) {
    if (!building() || bench_.chosen < 0) return;
    theia::setWay(params_, size_t(bench_.chosen), way);
    edited({});
}

void Engine::touchDown(float x, float y) {
    touchX_ = x;
    touchY_ = y;
    camera_.stop();
    grabbing_ = dragged_ = false;
    if (!cameraReady_) return;
    if (building()) {
        grabbing_ = bench_.down(camera_.matrices(), pxPerDp_, params_, x, y);
        downX_ = x;
        downY_ = y;
        downAt_ = now_;
        return;
    }
    if (!aiming_ || scene_.mixed || mode_ != RunMode::Staged || launchPending_) return;
    const Vec3f impactor = toFloat(builder_.staging().impactor.pos);
    const CameraMatrices m = camera_.matrices();
    float px, py, depth;
    Vec3f at;
    if (!m.project(impactor, px, py, depth) || !aimPoint(x, y, at)) return;
    const float reach = std::max(1.5f * float(builder_.staging().impactor.radius) / m.pixelSize(depth), 32.0f * pxPerDp_);
    if (std::hypot(x - px, y - py) > reach) return;
    grabbing_ = true;
    grabOffset_ = impactor - at;
}

void Engine::touchMove(float x, float y) {
    if (building()) {
        dragged_ |= std::hypot(x - downX_, y - downY_) > 6.0f * pxPerDp_;
        if (grabbing_) {
            if (!dragged_) return;
            if (const std::optional<Vec3d> shift = bench_.move(camera_.matrices(), pxPerDp_, params_, x, y)) edited(*shift);
            return;
        }
    } else if (scene_.mixed && grabbing_) {
        return;  // it has started meanwhile
    }
    if (!grabbing_) {
        if (cameraReady_) {
            if (snap_ != CameraSnap::Track && snap_ != CameraSnap::Ground) takeOver();
            camera_.orbit(x - touchX_, y - touchY_);
        }
        touchX_ = x;
        touchY_ = y;
        return;
    }
    dragged_ |= std::hypot(x - touchX_, y - touchY_) > 6.0f * pxPerDp_;
    Vec3f at;
    if (!dragged_ || !aimPoint(x, y, at)) return;
    const Staging& s = builder_.staging();
    if (!params_.custom) {
        params_.custom = true;
        params_.customPos = toFloat(s.impactor.pos - s.target.pos);
        params_.customVel = toFloat(s.impactor.vel - s.target.vel);
    }
    if (aimTool_ == AimTool::Pull) {
        sling_ = at;
        params_.customVel = limited((toFloat(s.impactor.pos) - at) * kPullVelocity, kMaxLaunchSpeed);
    } else {
        // Both bodies orbit the center of mass at the origin; this puts the impactor under the finger.
        const double share = s.target.mass / (s.target.mass + s.impactor.mass);
        params_.customPos = limited((at + grabOffset_) / float(share), kMaxLaunchDistance);
    }
    stageDirty_ = true;
    lastEdit_ = now_;
}

void Engine::touchUp(float vx, float vy, bool tapped) {
    if (!grabbing_ && cameraReady_) camera_.fling(vx, vy);
    if (building()) {
        // A finger that leaves soon and was no tap has been joined by a second one: that is a pinch.
        bench_.up(!dragged_ && (tapped || now_ - downAt_ > kPressTime), tapped);
        lastPublish_ = kNever;
    }
    grabbing_ = dragged_ = false;
}

// --- Telemetry ------------------------------------------------------------------------------------

// The latest moment of a run at which all sums are complete. Within a cycle the black holes have swallowed more already than
// the matter is short of in them.
const gpu::SimState& Engine::lastBooks() const { return recorder_.empty() ? live_ : recorder_.back().state; }
double Engine::energyDrift(const gpu::SimState& s) const {
    double most = energyScale_;
    for (const gpu::Hole& h : s.hole)
        if (h.horizon > 0) most = std::max(most, double(h.met));  // two holes on each other have more than all matter around them
    return (totalEnergy(s) - baseEnergy_) / most * 100.0;
}
double Engine::angularDrift(const gpu::SimState& s) const {
    return length(angularMomentum(s) - baseAngular_) / angularScale_ * 100.0;
}
double Engine::frontStrength(double power) const { return std::min(std::sqrt(std::max(power, 0.0) / (0.6 * shockScale_)), 1.2); }

double Engine::shownForce() const {
    if (sim_->settings().small) return 0;
    if (mode_ == RunMode::Running) {  // the picture of a live run is a little behind what the solver knows
        const double t = shownTime();
        size_t i = 1;
        while (i < fronts_.size() && fronts_[i].time < t) ++i;
        if (i >= fronts_.size()) return fronts_.empty() ? 0 : frontStrength(fronts_.back().power);
        const FrontPower &a = fronts_[i - 1], &b = fronts_[i];
        return frontStrength(std::lerp(a.power, b.power, std::clamp((t - a.time) / (b.time - a.time), 0.0, 1.0)));
    }
    if (mode_ != RunMode::Replay || !playing_) return 0;
    const Recorder::Bracket k = recorder_.bracket(playhead_);
    return frontStrength(std::lerp(recorder_[k.a].state.frontPower, recorder_[k.b].state.frontPower, float(k.fraction)));
}

// Most collisions send out shock fronts, which are felt as they set out. A piece that comes down softly, or sinks into
// what is molten already, only heats: 0 if it was not one of those.
double Engine::softHit(const ImpactEvent& e) const {
    for (const Blast& b : blasts_)
        if (std::abs(b.time - e.time) < 0.7) return 0;
    return 0.6 * std::clamp(std::sqrt(std::max(e.power, 0.0) / shockScale_), 0.0, 1.0);
}

// Blasts of a live run, as soon as the picture gets to them and it is known how strong they are.
void Engine::feelBlasts() {
    if (mode_ != RunMode::Running) return;
    for (; felt_ < blasts_.size(); ++felt_) {
        const Blast& b = blasts_[felt_];
        const double age = shownTime() - b.time - kTouch, strength = frontStrength(b.power);
        if (age < 0 || (strength < 0.45 && blastWatch_.time() < b.peak + 0.03)) return;
        if (age < 0.5) feel(strength);  // else nobody was looking then
    }
}

void Engine::feel(double strength) {
    clockNow_.strength[clockNow_.hits++ % clockNow_.strength.size()] = std::max(strength, 0.05);
}

// What this device really does during a run: every ten seconds at first, every ten minutes in the end.
void Engine::logPace() {
    if (mode_ != RunMode::Running) {
        logAt_ = -1;
        return;
    }
    if (logAt_ < 0) logFrom_ = now_;
    else if (now_ - logAt_ < std::clamp(0.1 * (now_ - logFrom_), 10.0, 600.0)) return;
    if (logAt_ >= 0) {
        const double span = now_ - logAt_, n = double(sim_->particles());
        std::string passes;
        for (int p = 0; p < GpuSim::kPassCount; ++p) {
            char one[32];
            std::snprintf(one, sizeof one, " %s %.2f", GpuSim::passName(GpuSim::Pass(p)), passNs_[size_t(p)] * n * 1e-6);
            passes += one;
        }
        std::string drawing;
        if (!hidden()) {
            char one[128];
            std::snprintf(one, sizeof one, ", %.1f drawing %ux%u at %.2f, glow at %.2f, softness %.2f%s%s", drawMs_, width_, height_, scale_,
                          std::min(glowScale_, 0.5f), softness_, skinReady_ ? ", liquid skin" : "", fullSharpness_ ? ", full sharpness" : "");
            drawing = one;
            for (uint32_t p = 0; p < Renderer::kParts; ++p) {
                std::snprintf(one, sizeof one, "%s %s %.2f", p ? "" : " (", Renderer::partName(Renderer::Part(p)), partMs_[p]);
                drawing += one;
            }
            drawing += ")";
        }
        char beat[160] = "";
        if (const auto b = swapchain_ ? swapchain_->takeBeat() : vk::Swapchain::Beat{}; b.pictures) {
            std::snprintf(beat, sizeof beat, " with %.1f %% off the beat of a display at %.0f Hz, %.0f ms from begin to display with %.1f to spare, %.1f %% other gaps",
                          100.0 * b.off / b.pictures, swapchain_->refreshHz(), moments_.delay() * 1e3, moments_.margin() * 1e3,
                          100.0 * otherGaps_ / double(std::max<uint64_t>(frame_ - logFrame_, 1)));
        }
        char left[96];
        if (builder_.staging().params.scene())
            std::snprintf(left, sizeof left, "%.1f %% whole, %.2f %% swallowed", outcome_.wholePercent, outcome_.swallowedPercent);
        else
            std::snprintf(left, sizeof left, "disk %.2f and moon seed %.2f lunar masses", outcome_.diskMassLunar * scene_.unit.mass(),
                          outcome_.moonSeedMassLunar * scene_.unit.mass());
        THEIA_LOGI("%.0fk at %.2f h: %.3f h/s of %.3f, %.0f steps/s, %.0f %s/s%s, GPU %.1f ms and %.1f idle at %.0f %% of its speed, frames wait %.1f%s, heat %d, energy off by "
                   "%.3f %%, spin by %.3f %%, %s, passes%s", n / 1000,
                   units::hours(liveTime_), units::hours(liveTime_ - logTime_) / span, units::hours(speed_ * kPace),
                   double(totalSteps_ - logSteps_) / span, double(frame_ - logFrame_) / span, hidden() ? "portions" : "pictures",
                   beat, hidden() ? hiddenMs_ : gpuMs_, idleMs_,
                   100 * std::min(bestSortNs_ / passNs_[size_t(GpuSim::Pass::Sort)], 1.0), waitMs_, drawing.c_str(), thermalStatus_, energyDrift(lastBooks()), angularDrift(lastBooks()),
                   left, passes.c_str());
    }
    logAt_ = now_;
    logTime_ = liveTime_;
    logSteps_ = totalSteps_;
    logFrame_ = frame_;
    otherGaps_ = 0;
}

void Engine::publish() {
    lastPublish_ = now_;
    logPace();
    Published p;
    const Staging& s = builder_.staging();
    const units::Unit unit = s.params.unit();
    p.heard = heard_;
    p.params = params_;
    p.autoParticles = autoMeasured_ ? autoParticles_ : 0;
    p.hits = s.approach.hits;
    p.impactAngleDeg = s.approach.impactAngleDeg;
    p.impactSpeedKms = units::kms(s.approach.impactSpeed * unit.speed());
    p.impactSpeedRatio = s.escapeSpeed > 0 ? s.approach.impactSpeed / s.escapeSpeed : 0;
    p.missDistance = std::max(0.0, s.approach.closestApproach - s.contactDistance) * unit.length;
    p.impactParameter = s.impactParameter;
    p.angularMomentum = s.angularMomentum * unit.spin() / units::kEarthMoonAngMom;
    p.speedAtInfinityKms = units::kms(s.velocityAtInfinity * unit.speed());
    p.topSpeedKms = s.params.scene() ? units::kms(topSpeed() * unit.speed()) : 0;
    if (s.params.galaxies()) {
        for (const BodyState& b : s.bodies) p.parts.push_back({b.ordinal});
    } else if (s.params.scene()) {
        const std::vector<Motion> motions = motionsOf(s.params);
        for (size_t i = 0; i < motions.size(); ++i) p.parts.push_back({s.bodies[i].ordinal, motions[i].host, motions[i].way});
    }
    p.chosen = bench_.chosen;
    p.taps = bench_.taps;
    p.trackedId = trackId_;
    p.camera = snap_;
    p.bookmarks = bookmarks_;
    for (ImpactEvent& e : p.bookmarks) {
        e.massLunar *= unit.mass();
        e.position = e.position * float(unit.length);
    }

    if (const Meeting& m = s.forecast.first; m.a >= 0) {
        p.encounter = {s.bodies[size_t(m.a)].id, s.bodies[size_t(m.b)].id, m.touch, units::hours(m.time), m.distance * unit.length,
                       s.contactDistance * unit.length, units::kms(m.speed * unit.speed())};
    }

    Telemetry& t = p.telemetry;
    t.mode = mode_;
    t.hours = units::hours(shownTime());
    t.endHours = units::hours(recorder_.endTime());
    t.settling = drifted_ || rebuild_ || stageDirty_ || work_ != Work::None
                     ? 0.0 : 1.0 - double(settleLeft_) / std::max(1, options_.settleCycles);
    t.launchPending = launchPending_;
    t.playing = playing_;
    t.speed = mode_ == RunMode::Replay ? replaySpeed_ : speed_;
    t.reach = pacer_.capacity() >= 0 && !sim_->flying() ? pacer_.capacity() * cycleTime() / kPace : passMeasured_ ? staminaPace(sim_->particles()) : 0.0;
    t.fps = fps_;
    t.gpuMs = gpuMs_;
    t.renderScale = scale_;
    t.particles = sim_->particles();
    t.thermalStatus = thermalStatus_;
    t.duty = governor_.plan().duty;
    t.recordedMb = double(recorder_.bytes()) / 1048576.0;
    t.branchedAtHours = branchedAt_;
    if (mode_ == RunMode::Staged) {
        t.angularMomentum = p.angularMomentum;
        for (const SceneBody& b : scene_.bodies) t.outcome.planetMass = std::max(t.outcome.planetMass, b.massLunar * units::kLunarMass);
        t.outcome.planetRadius = scene_.planetRadius;
        t.outcome.rocheLimit = scene_.roche;
        t.outcome = inEarths(t.outcome, unit);
    } else {
        const gpu::SimState& st = shownState();
        const double mass = sim_->config().particleMass * double(sim_->particles());
        const gpu::SimState& books = mode_ == RunMode::Replay ? st : lastBooks();
        t.energyDriftPct = energyDrift(books);
        t.angularMomentumDriftPct = angularDrift(books);
        t.angularMomentum = length(angularMomentum(st)) * unit.spin() / units::kEarthMoonAngMom;
        t.maxSpeedKms = units::kms(st.maxSpeed * unit.speed());
        t.vaporPct = s.params.galaxies() ? st.vaporMass * kSunsAYear : 100.0 * st.vaporMass / mass;
        t.meltPct = 100.0 * st.meltMass / mass;
        t.stepSeconds = st.dt * units::kTimeS;
        t.stepsPerSecond = mode_ == RunMode::Running ? stepRate_ : 0.0;
        t.rate = rate_;
        t.shockShare = !(live_.engines & ENGINE_SHOCK) ? 0 : !(live_.engines & ENGINE_USUAL) ? 1 : 2;
        const std::vector<Clump>* bodies = &clumps_;
        t.outcome = outcome_;
        if (mode_ == RunMode::Replay) {
            const Recorder::Bracket k = recorder_.bracket(playhead_);
            const Snapshot& near = recorder_[k.fraction >= 0.5 && recorder_[k.b].analyzed ? k.b : k.a];
            bodies = &near.clumps;
            t.outcome = near.outcome;
        }
        t.outcome = inEarths(t.outcome, unit);
        for (const Clump& c : *bodies) p.bodies.push_back(inEarths(c, unit));
        p.ordinals = bodyOrdinals(*bodies, s);
        p.result.hours = t.endHours;  // the solver may be ahead of that, but only what is recorded can be saved
        p.result.energyDriftPct = energyDrift(lastBooks());
        p.result.angularMomentumDriftPct = angularDrift(lastBooks());
        p.result.outcome = inEarths(outcome_, unit);
        for (size_t i = 0; i < recorder_.size(); ++i)
            p.result.peakTempK = std::max(p.result.peakTempK, recorder_[i].outcome.peakTempK);
    }

    // Shock heating against time, for the strip behind the timeline. For galaxies: how many stars are born.
    const uint64_t key = recorder_.empty() ? 0 : recorder_.back().serial * 4096 + recorder_.size();
    if (key != curveKey_) {
        curveKey_ = key;
        constexpr int kSamples = 192;
        std::vector<double> power(kSamples, 0.0);
        const double end = std::max(recorder_.endTime(), 1e-9);
        for (size_t i = 1; i < recorder_.size(); ++i) {
            const Snapshot &a = recorder_[i - 1], &b = recorder_[i];
            const double w = s.params.galaxies() ? double(b.state.vaporMass) : (dissipated(b.state) - dissipated(a.state)) / std::max(b.time - a.time, 1e-9);
            for (int k = int(a.time / end * kSamples); k <= std::min(int(b.time / end * kSamples), kSamples - 1); ++k)
                power[size_t(k)] = std::max(power[size_t(k)], w);
        }
        const double most = *std::max_element(power.begin(), power.end());
        shockCurve_.assign(kSamples, 0.0f);
        if (most > 0) std::transform(power.begin(), power.end(), shockCurve_.begin(), [&](double w) { return float(w / most); });
        if (recorder_.size() < 2) shockCurve_.clear();
    }
    p.shockCurve = shockCurve_;

    if (device_.lost()) p.failure = "The graphics driver stopped responding.";
    std::lock_guard lock(publishMutex_);
    published_ = std::move(p);
}

}  // namespace theia

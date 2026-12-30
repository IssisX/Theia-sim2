// The simulator as the app sees it: staging, live physics, recording, replay, branching,
// camera, slingshot and quality scaling, advanced one display frame at a time.
//
// Threading: everything runs on one render thread. Other threads use only post(), published()
// and frameClock().
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "core/run_file.h"
#include "engine/analyzer.h"
#include "engine/budget.h"
#include "engine/governor.h"
#include "engine/gpu_clock.h"
#include "engine/moments.h"
#include "engine/pacer.h"
#include "engine/scene.h"
#include "gpu/renderer.h"
#include "gpu/swapchain.h"

namespace theia {

// Enum order is shared with the Kotlin model.
enum class RunMode : uint8_t { Staged, Running, Paused, Replay };
enum class CameraSnap : uint8_t { Auto, Manual, Top, Edge, Tilt, Impact, Disk, Track, Ground };  // Manual: only fingers move it
enum class AimTool : uint8_t { Pull, Move };
enum class AimPlane : uint8_t { Orbital, Screen };

struct Telemetry {
    RunMode mode = RunMode::Staged;
    double hours = 0, endHours = 0;
    double settling = 0;              // 0..1, launch becomes possible at 1
    bool launchPending = false, playing = false;
    double energyDriftPct = 0, angularMomentumDriftPct = 0;
    double angularMomentum = 0;       // of today's Earth-Moon system
    double maxSpeedKms = 0, vaporPct = 0, meltPct = 0;
    Outcome outcome;                  // at the shown moment
    double stepSeconds = 0, stepsPerSecond = 0, rate = 0;
    double reach = 0;                 // the fastest pace this GPU manages with these particles, 1 = normal, 0 = not known yet
    float speed = 1;
    double fps = 0, gpuMs = 0, renderScale = 0;
    uint32_t particles = 0;
    int thermalStatus = 0;
    double duty = 1, recordedMb = 0, branchedAtHours = -1;
    int shockShare = 0;               // of the run so far, calculated by the shock engine: 0 = nothing, 1 = all, 2 = a part
};

// The part of the telemetry that is worth reading on every display frame.
struct FrameClock {
    double hours = 0, endHours = 0;
    double force = 0;    // of the shock fronts at the shown moment, 1 = a usual impact. 0 while time stands still
    uint32_t hits = 0;   // how many there were that should be felt and heard. One picture can pass several
    std::array<double, 4> strength{};  // of the last ones, the k-th at k % 4, in the same measure
};

// What the run has come to, whatever moment is on screen.
struct RunResult {
    double hours = 0, energyDriftPct = 0, angularMomentumDriftPct = 0, peakTempK = 0;
    Outcome outcome;
};

// Masses are in M_earth or lunar masses here, lengths in R_earth and speeds in km/s, for small worlds too. Only `params`
// keeps a launch by hand in the units that it is calculated in.
struct Published {
    uint64_t heard = 0;               // number of the last command that was done before this, see post()
    Telemetry telemetry;
    RunResult result;
    ImpactParams params;              // the slingshot edits these natively; particleCount 0 = automatic
    uint32_t autoParticles = 0;       // measured for this device, 0 until then
    bool hits = true;
    double impactAngleDeg = 0, impactSpeedKms = 0, impactSpeedRatio = 0, missDistance = 0, impactParameter = 0,
           angularMomentum = 0, speedAtInfinityKms = 0;
    // Which two bodies of a scene are going to meet first, by their ids, 0 = none. `torn`: where they touch, or where a
    // black hole tears the other one.
    struct Encounter { uint32_t a = 0, b = 0; bool touch = false; double hours = 0, distance = 0, torn = 0, speedKms = 0; } encounter;
    double topSpeedKms = 0;           // of a scene: the bright end of the colors for speed
    // Of each body of a scene before its start: its name, the one it goes by (-1 = none) and what it does about that.
    struct Part { uint32_t ordinal = 0; int host = -1; Way way = Way::ByHand; };
    std::vector<Part> parts;
    int chosen = -1;                  // of them, in the scene builder
    int taps = 0;                     // of a finger there, beside all bodies
    std::vector<Clump> bodies;        // Earth first
    std::vector<uint32_t> ordinals;   // for bodyName()
    uint32_t trackedId = 0;
    CameraSnap camera = CameraSnap::Auto;
    std::vector<ImpactEvent> bookmarks;
    std::vector<float> shockCurve;    // shock heating over the recording, evenly spaced, 0..1
    std::string failure;              // set once the GPU can no longer be used
};

class Engine {
public:
    struct Options {
        bool validation = false;
        Recorder::Budget recorder{size_t(384) << 20, {}, size_t(4) << 30};  // the folder decides which one counts
        int settleCycles = 15;
        uint32_t autoParticles = 0;   // from an earlier measurement on this device, 0 = measure
        double solverMs = 0;          // headless runs: fixed physics budget per frame, 0 = governed
        float renderScale = 0;        // headless runs: fixed resolution, 0 = governed
        float glowScale = 0;          // the same for all that is blurry, 0 = as the rest
        std::string pipelineFile;     // keeps what the GPU driver has translated for the next start
    };
    explicit Engine(const Options& options);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    bool init(const std::vector<const char*>& instanceExtensions, bool presentable);
    const std::string& error() const { return device_.error(); }
    vk::Device& device() { return device_; }
    const Renderer::Surfaces& surfaces() const { return renderer_->surfaces(); }

    // --- Any thread ---------------------------------------------------------------------------
    uint64_t post(std::function<void(Engine&)> command);  // returns its number: 1 for the first, then counting on
    void setWake(std::function<void()> wake) { wake_ = std::move(wake); }  // before other threads exist
    Published published() const;
    FrameClock frameClock() const;
    double tumble() const { return tumble_; }  // of loose rocks, 0 to 1, where every one of them lies as it did at 0

    // --- Render thread: output ----------------------------------------------------------------
    bool attachSurface(VkSurfaceKHR surface, uint32_t width, uint32_t height, float pxPerDp);  // false: see error()
    void resize(uint32_t width, uint32_t height, float pxPerDp);
    void detachSurface();
    void attachOffscreen(uint32_t width, uint32_t height, float pxPerDp);
    std::vector<uint8_t> readPixels();  // RGBA of the last offscreen frame

    // Advances by one display frame. False when nothing moves: sleep until the wake callback.
    // Without an output it only does physics, and only in the background. `offers`: the refreshes of the display that
    // Android names for this picture. Without them, while nothing moves by itself, and where the window takes no such time,
    // it appears as soon as it can.
    bool frame(double now, std::span<const Refresh> offers = {});
    double rest() const { return rest_; }  // seconds to leave the GPU alone before the next frame() in the background
    float targetFps() const { return governor_.plan().targetFps; }
    float displayFps() const { return governor_.plan().displayFps; }  // what to ask the display for
    bool dozes() const { return governor_.plan().dozes; }
    double skip() const { return moments_.skip(); }  // seconds that the next frame should come later than usual

    // --- Render thread: commands --------------------------------------------------------------
    // Before launch only; particleCount 0 = automatic. Picked: another one from the list, and not the same with a slider moved.
    void setParams(const ImpactParams& p, bool picked = false);
    void start();
    void pause();
    void resume();
    void reset();
    void scrubTo(double hours);
    void replay(float speed);
    void stopReplay();
    void goLive();
    void branchHere();
    // The whole run, for any thread to write to storage. Without moments when there is none. It ends where the run
    // stands now, which takes the GPU a moment, or else with what is recorded and costs nothing.
    SavedRun capture(bool present = true);
    // Puts a saved run in place of the present one, paused where it was left. From there it goes on like any other.
    void open(SavedRun run);
    void setSpeed(float speed);  // 1 = normal; anything above what the GPU can do = as fast as it goes
    // On: a run goes on at full speed while there is nothing to draw into, and pauses at the next multiple of so many
    // simulated hours, 0 or less = never.
    void setBackground(bool on, double pauseEvery = 0);
    // Of the GPU time that drawing and physics may take: 1 = all of it. 0 holds the physics where it is, settling planets
    // and a pending start included, and later goes on from there.
    void setShare(float share);

    void setViewMode(uint32_t mode);
    void setOverlays(uint32_t mask);
    void setSoftness(float softness);  // 0 = hard solid balls .. 1 = soft glow
    void setLiquidSkin(bool on);       // the balls close into one liquid surface
    void setCutOpen(bool on);          // the half above the plane of the orbits is left out
    void setShockInside(bool on);      // shock fronts shine through the rock
    void setFullSharpness(bool on);    // every dot of every picture, also where they then come slowly
    void setDebrisRain(bool on);       // rock that falls back burns, flashes where it lands and lights up the night side
    void setWorlds(bool on);           // planets are closed worlds of rock and lava until something breaks them
    void setSunlight(bool on);         // one sun that stands still: day and night, shadows, and air around the planets
    void setVapor(bool on);            // hot and thin matter is a cloud, not balls
    void setSea(bool on);              // what a crash leaves is a sea of lava with rafts of crust, not balls
    void setInsets(float left, float top, float right, float bottom, float cornerX = 0, float cornerY = 0);
    void setNames(float left, float bottom);
    // Android can change the size of a dp and leave the surface as it is.
    void setPxPerDp(float pxPerDp);
    void snap(CameraSnap s);
    void track(uint32_t id);  // 0 stops following
    void setAiming(bool on);
    void setAimTool(AimTool t) { aimTool_ = t; }
    void setAimPlane(AimPlane p) { aimPlane_ = p; }
    // The scene builder: while it is open, a finger chooses the bodies of a scene, moves and throws them. The others are
    // about the chosen one, before the start.
    void setBuilding(bool on);
    void choose(int body);  // -1 = none
    void addBody(BodyType type);
    void removeBody();
    void weighBody(float mass);  // in the unit of its kind
    void setWay(Way way);
    void touchDown(float x, float y);
    void touchMove(float x, float y);
    void touchUp(float vx, float vy, bool tapped = false);  // pixels per second
    void pinch(float scale, float dx, float dy);

    void setThermal(int status) { thermalStatus_ = status; }
    void setDisplayHz(float hz) { displayHz_ = hz; }

    // --- Tests --------------------------------------------------------------------------------
    RunMode mode() const { return mode_; }
    const Recorder& recorder() const { return recorder_; }
    const std::vector<ImpactEvent>& bookmarks() const { return bookmarks_; }
    const gpu::SimState& liveState() const { return live_; }
    const Staging& staging() const { return builder_.staging(); }
    const Scene& scene() const { return scene_; }
    const Governor::Plan& plan() const { return governor_.plan(); }
    const Camera& camera() const { return camera_; }
    double shockScale() const { return shockScale_; }
    void waitForAnalysis();  // everything recorded so far has clumps and events

private:
    static constexpr uint32_t kMaxMarks = 128;
    static constexpr uint32_t kPictureStamp = kMaxMarks + 2, kStamps = kPictureStamp + 1 + Renderer::kParts;  // after those of the physics
    struct Slot {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer draw = VK_NULL_HANDLE, solve = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkQueryPool queries = VK_NULL_HANDLE;
        vk::Buffer state, staging;
        std::vector<GpuSim::Slice> marks;
        bool pending = false, launched = false, running = false;
        bool drawn = false;  // also holds a picture, not only physics
        bool drawnLast = false;  // after the physics
        double expectedMs = 0;   // of the GPU for all of it, 0 = nobody counts on it
        double handed = 0;       // when the GPU got the first of it, by the app's clock
        bool timed = false;      // the picture is meant for a certain refresh of the display
        double foreseen = 0;     // when it was expected to be ready
        bool still = false;      // the picture is one at rest, with every dot
        uint64_t runId = 0, cyclesDone = 0;
        bool ready = false;  // a finished cycle was waiting for its hand-over
        uint32_t probed = 0;     // for which landing it looked at the ground under the eye, 0 = none
        uint64_t snapA = 0, snapB = 0, membership = 0, crust = 0;  // what the renderer's inputs hold. crust: also homes and net
    };
    enum class Work : uint8_t { None, Upload, Translate, Restore };

    void runCommands();
    void collect(Slot& s);
    void takeSnapshots(const gpu::SimState& s);
    void watchBlasts(const gpu::SimState& s);
    void takeAnalysis();
    void drain();  // collects every submitted frame; the device is idle afterwards
    void applyStaging();
    void applyParticleCount(uint32_t n);
    double staminaPace(double particles) const;
    void measureParticleCount();
    void beginRun();
    void markPlanets(double targetTurned, double impactorTurned, uint64_t placement);
    void lookAtPlanets(gpu::FrameUniforms& u) const;
    void lookIntoSpace(gpu::FrameUniforms& u, const CameraMatrices& view) const;
    double topSpeed() const;
    double looseness() const;
    void continueFrom(const Snapshot& at);
    void planCoast(double from, const ParticleState* found = nullptr);
    double pace() const;  // that the picture is to go at, in code time per second
    void recordPresent();
    void prepareSolver();
    bool editing() const;
    bool measuredRock() const { return builder_.staging().params.measured(); }  // of the planets on screen
    bool hidden() const { return !swapchain_ && !offscreen_.handle; }
    bool workHidden(Slot& s, double dt);
    bool submitPicture(Slot& s, uint32_t index, double dt, const vk::Swapchain::Frame* output, double showAt, VkFence done);
    bool submitSolver(Slot& s, double dt, VkFence done);
    bool submit(VkCommandBuffer cmd, const vk::Swapchain::Frame* output, VkFence done);
    bool giveUp();
    void recordSolver(VkCommandBuffer cmd, Slot& s, double dt);
    double through() const;
    double aim(Slot& s, double now, std::span<const Refresh> offers);
    void loseAim();
    void foresee(VkCommandBuffer cmd);
    void copyState(VkCommandBuffer cmd, const vk::Buffer& to);
    void advanceReplay(double dt);
    void updateScene(double dt);
    void updateCamera(double dt);
    void updateGround();
    void updateNight(bool first);  // the same in a galaxy
    void readGround(uint32_t index);
    void stand();
    Vec3d overhead() const;
    double groundBin() const;
    void loadReplayFrame(Slot& s, uint32_t index);
    void fillUniforms(uint32_t index, const CameraMatrices& m);
    Renderer::Counts paintOverlays(uint32_t index, const CameraMatrices& m, double dt);
    void ensureRenderer(VkFormat format);
    bool prepareTargets();
    float glow() const;
    void feel(double strength);
    void feelBlasts();
    void publish();
    void logPace();
    bool animating() const { return moving() || turning(); }
    bool moving() const;
    double stir(double dt);
    bool turning() const;  // planets that show on the setup page which way and how fast they turn, or stars that boil
    bool held() const { return share_ <= 0; }

    double cycleTime() const { return GpuSim::kCycle * (live_.dt > 0 ? live_.dt : coastEnd_ > 0 ? stepSize_ : 0.01); }
    double shownTime() const;
    const gpu::SimState& shownState() const;
    const gpu::SimState& lastBooks() const;
    double energyDrift(const gpu::SimState& s) const;
    double angularDrift(const gpu::SimState& s) const;
    double frontStrength(double power) const;  // of shock fronts, 1 = a usual impact
    double shownForce() const;
    double softHit(const ImpactEvent& e) const;
    float escapeRadius() const;
    bool aimPoint(float x, float y, Vec3f& out) const;
    bool building() const { return bench_.open && mode_ == RunMode::Staged && params_.scene() && !params_.galaxies() && !launchPending_; }
    void edited(const Vec3d& shift);  // a body of the scene, with which all went that far
    void otherUnit();                 // the scene has its first star, or lost its last
    void follow(uint32_t id);
    void takeOver();
    void frameAll(double k);
    void frameScene(double k, double passed);  // `passed`: code time since the picture before
    Vec3f stagedPlace() const;
    bool planetInSight() const;
    bool startInSight() const;
    bool inPicture(const SceneBody& b) const;
    void touch() { drawFrames_ = int(kFrameSlots) + 1; }

    Options options_;
    vk::Device device_;
    std::unique_ptr<RadixSortPipelines> sortPipelines_;
    std::unique_ptr<GpuSim> sim_;
    std::unique_ptr<Renderer> renderer_;
    std::unique_ptr<vk::Swapchain> swapchain_;
    vk::Image offscreen_;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    uint32_t width_ = 0, height_ = 0;
    float pxPerDp_ = 2.6f, scale_ = 0, glowScale_ = 0;
    bool reconfigure_ = false;
    Slot slots_[kFrameSlots];
    uint64_t frame_ = 0;
    int drawFrames_ = int(kFrameSlots) + 1;  // still to draw although nothing moves
    double tumble_ = 0;  // how far loose rocks have turned, 0 to 1
    double rested_ = 0, restTime_ = 0;  // for how many seconds, showing which moment
    float restSoftness_ = 0;
    double lastFrame_ = 0, now_ = 0;
    bool asleep_ = true;

    mutable std::mutex commandMutex_;
    std::vector<std::function<void(Engine&)>> commands_;
    uint64_t posted_ = 0, heard_ = 0;  // commands so far, and those that are done
    std::function<void()> wake_;

    // Staging.
    RunMode mode_ = RunMode::Staged;
    ImpactParams params_;                    // as set; particleCount 0 = automatic
    uint32_t autoParticles_ = 32768;
    bool autoMeasured_ = false;
    ScenarioBuilder builder_;
    std::vector<ParticleInit> particles_;
    std::vector<uint32_t> materials_;
    std::vector<uint8_t> crust_;
    std::vector<uint32_t> homes_;            // see ScenarioBuilder
    Net net_;
    std::array<Vec4f, FITS> homeHeat_{};
    std::vector<float> rims_;  // where the disc of each star ends, in its radii
    double top_ = 1;  // how far from its center Earth's particles reached when it was built
    uint64_t crustVersion_ = 1, crustPlacement_ = 0;  // of both. The latter: the builder's it is for, 0 = none of them
    double turned_[2] = {};                  // how far each planet has turned on the setup page, in radians
    double boiled_ = 0;                      // for how long stars have boiled there, in code time. The run on screen begins with it
    double hurry_ = 0;                       // how many patterns of their boiling gas go by in a second
    double launched_[2] = {};                // and how far when the run on screen began
    bool stageDirty_ = true, rebuild_ = true;
    Work work_ = Work::None;
    std::vector<Vec3d> placed_;              // where the particles of each body are on the GPU
    bool drifted_ = false;                   // bodies were moved after settling began
    double lastEdit_ = -1;
    int settleLeft_ = 0;
    double settleBegan_ = 0;
    float stepSize_ = 0.01f;  // the solver's latest
    bool launchPending_ = false, launchNow_ = false;

    // Live run.
    ParticleState restoreState_;
    gpu::SimState restoreAt_{};
    uint64_t runId_ = 1, cyclesDone_ = 0;
    gpu::SimState live_{};
    double liveTime_ = 0;                    // end of the last completed step
    Pacer pacer_;                            // shown moment inside the current step
    CycleEnds ends_;
    double liveShown_ = 0;
    uint64_t easingRun_ = 0;                 // run whose live picture the last frame showed, 0 = none
    double baseEnergy_ = 0, energyScale_ = 1, angularScale_ = 1, shockScale_ = 1;
    Vec3d baseAngular_{};
    uint32_t snapshotsTaken_ = 0;
    bool ackPending_ = false, intervalPending_ = false;
    float speed_ = 1;
    double branchedAt_ = -1;
    bool background_ = false, wasHidden_ = false;
    float share_ = 1;
    double backgroundEnd_ = 0;               // code time
    double rest_ = 0, hiddenMs_ = 10;        // hiddenMs_: measured GPU time of one portion

    // Recording.
    Recorder recorder_;
    Analyzer analyzer_;
    std::vector<Clump> clumps_;              // latest live analysis
    Outcome outcome_;
    double analyzedAt_ = 0;
    std::vector<gpu::Touch> contacts_;       // bodies of a scene that meet: see foresee()
    std::vector<uint8_t> membership_;
    uint64_t membershipVersion_ = 1;
    std::vector<ImpactEvent> bookmarks_;
    std::vector<Blast> blasts_;
    BlastWatch blastWatch_;
    static constexpr double kNever = -1e30;
    double touched_ = kNever;                // when two bodies of a scene were last close enough to crash
    struct FrontPower { double time, power; };
    std::vector<FrontPower> fronts_;         // of a live run, from the shown moment on
    double playhead_ = 0;
    float replaySpeed_ = 1;
    bool playing_ = false;

    // View.
    Scene scene_;
    Discs discs_;
    Camera camera_;
    CameraSnap snap_ = CameraSnap::Auto;
    std::optional<CameraSnap> firstSnap_;    // asked for before there was anything to look at
    bool autoFrame_ = true;
    bool newScene_ = false;                  // since the camera was last looked after
    bool newBody_ = false;                   // the same: the chosen one, which has to be seen
    bool unseen_ = false;                    // the same: it may be of another size, and is to be seen whole once
    std::optional<CameraPose> closeUp_;      // from here the run was started by hand, with some of the scene outside the picture
    bool cameraReady_ = false;               // before, nobody can see what a finger would move, nor does the camera know
    double autoRadius_ = 0;
    Vec3d autoCenter_{};
    Vec3f followPos_{}, stagedPos_{};  // of the body it goes along with, and of Earth before a start
    uint32_t followId_ = 1, trackId_ = 0;
    uint32_t viewMode_ = VIEW_THERMAL;
    uint32_t overlays_ = OVERLAY_LABELS | OVERLAY_TRAILS | OVERLAY_SHOCKS;
    float softness_ = 0;
    float skylight_ = 1;  // see night.h
    Vec3f earth_{};       // among the stars of a galaxy
    bool fullSharpness_ = false, liquidSkin_ = false, cutOpen_ = false, skinReady_ = false, shockInside_ = true, debrisRain_ = true, worlds_ = true, sunlight_ = true, vapor_ = true, sea_ = true, tiled_ = false, starry_ = false, galactic_ = false;
    Vec3d sky_{};            // where most of the loose matter is, from Earth; zero when it is all around or not known
    bool looking_ = false;   // for the best place, until that is known
    uint32_t landing_ = 0;   // counts them, and worlds. What a picture saw before is no news for a later one
    double followTime_ = 0;  // shown when the camera last moved along with a body
    bool lostSight_ = false; // no planet was in the picture when the app was left
    double groundTime_ = 0;  // shown when the eye last rode with the ground
    float gridFade_ = 0, rocheFade_ = 0, escapeFade_ = 0;
    std::array<uint8_t, 64> labelMemory_{};
    std::array<TagGlide, 64> labelGlide_{};
    double calm_ = 0;        // for how long nothing has moved the names
    bool untidy_ = true;     // they still have to look for their best places
    bool namesAnew_ = true;  // another scene since they did so
    bool aiming_ = false, grabbing_ = false, dragged_ = false;
    AimTool aimTool_ = AimTool::Pull;
    AimPlane aimPlane_ = AimPlane::Orbital;
    Vec3f sling_{}, grabOffset_{};
    float touchX_ = 0, touchY_ = 0, downX_ = 0, downY_ = 0;
    double downAt_ = 0;
    Bench bench_;

    // Quality and timing.
    Governor governor_;
    int thermalStatus_ = 0;
    float displayHz_ = 120;
    std::vector<FlightPoint> coast_;  // of small worlds, until shortly before they touch
    double coastEnd_ = 0;
    // GPU nanoseconds per particle. Until a pass has been seen: those of a mid-range phone.
    std::array<double, GpuSim::kPassCount> passNs_{60, 3, 10, 300, 40, 60, 3, 10, 30, 40, 5, 70, 3, 1, 4, 6};
    std::array<bool, GpuSim::kPassCount> passSeen_{};
    bool passMeasured_ = false;
    double bestSortNs_ = 1e9;
    Budget budget_;
    Vec3f lastEye_{};
    double drawMs_ = 0, gpuMs_ = 0, idleMs_ = 0;  // of the GPU, per frame
    double stillMs_ = 0;                          // and what a picture with every dot takes, or would take
    std::array<double, Renderer::kParts> partMs_{};  // what drawMs_ consists of
    uint64_t gpuEnd_ = 0;                         // when it was through with the frame before, by its own clock
    double gpuTime_ = 0;                          // the same in seconds since the first frame
    double through_ = 0;                          // and by the app's clock
    GpuClock gpuClock_;
    double waitMs_ = 0;                           // how long a frame waits until the GPU gets to it
    double aimedAt_ = 0, handing_ = 0;            // when the latest picture got its moment, and how long it takes from there to the GPU
    Moments moments_;
    uint32_t otherGaps_ = 0;                      // between pictures than the one before, since the latest entry of logPace()
    double windowStart_ = -1, windowTime_ = 0, rate_ = 0, stepRate_ = 0, fps_ = 0;
    uint64_t windowSteps_ = 0, windowFrames_ = 0, totalSteps_ = 0;
    double logFrom_ = 0, logAt_ = -1, logTime_ = 0;  // the first and the last entry of logPace()
    uint64_t logSteps_ = 0, logFrame_ = 0;
    FrameClock clockNow_;                    // refreshed every frame
    size_t felt_ = 0;                        // blasts of a live run that are done with

    mutable std::mutex publishMutex_;
    Published published_;
    FrameClock publishedClock_;
    double lastPublish_ = -1;
    uint64_t curveKey_ = 0;
    std::vector<float> shockCurve_;
};

}  // namespace theia

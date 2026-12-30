// JNI entry points. Kotlin counterpart: com.issisx.theia.engine.NativeEngine.
#include <android/native_window_jni.h>
#include <jni.h>

#include <chrono>
#include <future>

#include "core/log.h"
#include "core/palette.h"
#include "core/run_file.h"
#include "core/units.h"
#include "jni/host.h"

namespace theia {
namespace {

Host& host(jlong handle) { return *reinterpret_cast<Host*>(handle); }

std::string text(JNIEnv* env, jstring s) {
    const char* chars = env->GetStringUTFChars(s, nullptr);
    std::string out = chars;
    env->ReleaseStringUTFChars(s, chars);
    return out;
}

// Has the render thread do `job` and waits for it. After false it may still do it later, so `job` must own what it uses.
bool onRenderThread(Host& h, std::function<void(Engine&)> job) {
    if (!h.answers()) return false;
    const auto done = std::make_shared<std::promise<void>>();
    h.engine().post([done, job = std::move(job)](Engine& e) {
        job(e);
        done->set_value();
    });
    return done->get_future().wait_for(std::chrono::seconds(60)) == std::future_status::ready;
}

// A run on its way from the render thread.
struct Capture {
    SavedRun run;
    Published state;  // as it was then
    std::promise<void> done;
    std::shared_future<void> taken = done.get_future().share();
};

// Waits for it. False when there was no run to be had.
bool taken(const Capture& c) {
    return c.taken.wait_for(std::chrono::seconds(60)) == std::future_status::ready && !c.run.moments.empty();
}

std::atomic<float> written{0};  // of the run being saved, 0..1

// Values in the order NativeState.decode() reads them.
class Writer {
public:
    Writer(double* out, size_t capacity) : out_(out), capacity_(capacity) {}
    Writer& operator<<(double v) {
        if (size_ < capacity_) out_[size_] = v;
        ++size_;
        return *this;
    }
    size_t size() const { return size_; }

private:
    double* out_;
    size_t capacity_, size_ = 0;
};

void write(Writer& w, const Outcome& o) {
    w << o.planetMass << o.planetRadius << o.rocheLimit << o.diskMassLunar << o.diskIronFraction * 100.0
      << o.escapingPercent << o.moonSeedMassLunar << o.peakTempK << o.wholePercent << o.swallowedPercent;
}

void write(Writer& w, const Published& p) {
    const Telemetry& t = p.telemetry;
    w << double(t.mode) << t.hours << t.endHours << t.settling << t.launchPending << t.playing << t.energyDriftPct
      << t.angularMomentumDriftPct << t.angularMomentum << t.maxSpeedKms << t.vaporPct << t.meltPct;
    write(w, t.outcome);
    w << t.stepSeconds << t.stepsPerSecond << t.rate << t.reach << t.speed << t.fps << t.gpuMs << t.renderScale << t.particles
      << t.thermalStatus << t.duty << t.recordedMb << t.branchedAtHours << t.shockShare;
    w << p.result.hours << p.result.energyDriftPct << p.result.angularMomentumDriftPct << p.result.peakTempK;
    write(w, p.result.outcome);

    const ImpactParams& q = p.params;
    w << double(p.heard) << q.angleDeg << q.velocity << q.massRatio << q.coreFraction << q.coolingBoost << double(q.seed) << q.particleCount
      << q.custom << q.customPos.x << q.customPos.y << q.customPos.z << q.customVel.x << q.customVel.y << q.customVel.z
      << q.targetSpin << q.impactorSpin << q.shockEngine << q.measuredRock << q.small() << double(q.bodies.size());
    for (const PlacedBody& b : q.bodies)
        w << double(b.type) << b.mass << b.coreFraction << b.pos.x << b.pos.y << b.pos.z << b.vel.x << b.vel.y << b.vel.z << b.told;
    w << p.autoParticles << p.hits << p.impactAngleDeg << p.impactSpeedKms << p.impactSpeedRatio << p.missDistance
      << p.impactParameter << p.angularMomentum << p.speedAtInfinityKms;
    const Published::Encounter& m = p.encounter;
    w << (m.a != 0) << m.touch << m.hours << m.distance << m.torn << m.speedKms << p.topSpeedKms;
    w << double(p.parts.size());
    for (const Published::Part& part : p.parts) w << part.ordinal << part.host << double(part.way);
    w << p.chosen << p.taps;
    w << p.trackedId << double(p.camera);

    w << double(p.bodies.size());
    for (size_t i = 0; i < p.bodies.size(); ++i) {
        const Clump& c = p.bodies[i];
        w << c.id << double(c.kind) << p.ordinals[i] << c.mass / units::kLunarMass << c.distance << c.orbit.semiMajor
          << c.orbit.periapsis << c.orbit.eccentricity << units::hours(c.orbit.period) << c.orbit.inclinationDeg
          << c.ironFraction * 100.0 << c.meanTempK;
    }
    double strongest = 1e-30;
    for (const ImpactEvent& e : p.bookmarks) strongest = std::max(strongest, e.power);
    w << double(p.bookmarks.size());
    for (const ImpactEvent& e : p.bookmarks)
        w << units::hours(e.time) << double(e.type) << std::sqrt(e.power / strongest) << e.massLunar;
    w << double(p.shockCurve.size());
    for (float v : p.shockCurve) w << v;
}

// Fills `out` and returns how many values the full state has; more than fit means a bigger array is needed.
jint fill(JNIEnv* env, const Published& p, jdoubleArray out) {
    double values[4096];
    Writer w(values, std::size(values));
    write(w, p);
    const jsize n = std::min({jsize(w.size()), jsize(std::size(values)), env->GetArrayLength(out)});
    env->SetDoubleArrayRegion(out, 0, n, values);
    return jint(w.size());
}

// Kotlin's Command enum, in the same order.
enum class Command : int {
    Start, Pause, Resume, Reset, Scrub, Replay, StopReplay, GoLive, Branch, Speed, ViewMode, Overlays, Snap, Track, Aiming,
    AimTool, AimPlane, Softness, Background, LiquidSkin, CutOpen, Share, ShockInside, DebrisRain, RealPlanets, Sunlight,
    VaporCloud, MagmaOcean, Sandbox, Choose, AddBody, RemoveBody, BodyMass, BodyWay, FullSharpness, GasSoftness
};

void execute(Engine& e, Command c, double v) {
    switch (c) {
        case Command::Start: e.start(); break;
        case Command::Pause: e.pause(); break;
        case Command::Resume: e.resume(); break;
        case Command::Reset: e.reset(); break;
        case Command::Scrub: e.scrubTo(v); break;
        case Command::Replay: e.replay(float(v)); break;
        case Command::StopReplay: e.stopReplay(); break;
        case Command::GoLive: e.goLive(); break;
        case Command::Branch: e.branchHere(); break;
        case Command::Speed: e.setSpeed(float(v)); break;
        case Command::ViewMode: e.setViewMode(uint32_t(v)); break;
        case Command::Overlays: e.setOverlays(uint32_t(v)); break;
        case Command::Snap: e.snap(CameraSnap(int(v))); break;
        case Command::Track: e.track(uint32_t(v)); break;
        case Command::Aiming: e.setAiming(v != 0); break;
        case Command::AimTool: e.setAimTool(AimTool(int(v))); break;
        case Command::AimPlane: e.setAimPlane(AimPlane(int(v))); break;
        case Command::Softness: e.setSoftness(float(v)); break;
        case Command::GasSoftness: e.setGasSoftness(float(v)); break;
        case Command::Background: e.setBackground(v != 0, v); break;
        case Command::LiquidSkin: e.setLiquidSkin(v != 0); break;
        case Command::CutOpen: e.setCutOpen(v != 0); break;
        case Command::Share: e.setShare(float(v)); break;
        case Command::ShockInside: e.setShockInside(v != 0); break;
        case Command::DebrisRain: e.setDebrisRain(v != 0); break;
        case Command::RealPlanets: e.setWorlds(v != 0); break;
        case Command::Sunlight: e.setSunlight(v != 0); break;
        case Command::VaporCloud: e.setVapor(v != 0); break;
        case Command::FullSharpness: e.setFullSharpness(v != 0); break;
        case Command::MagmaOcean: e.setSea(v != 0); break;
        case Command::Sandbox: e.setBuilding(v != 0); break;
        case Command::Choose: e.choose(int(v)); break;
        case Command::AddBody: e.addBody(BodyType(int(v))); break;
        case Command::RemoveBody: e.removeBody(); break;
        case Command::BodyMass: e.weighBody(float(v)); break;
        case Command::BodyWay: e.setWay(Way(int(v))); break;
    }
}

}  // namespace
}  // namespace theia

using namespace theia;

#define NATIVE(result, name) extern "C" JNIEXPORT result JNICALL Java_com_issisx_theia_engine_NativeEngine_##name

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM*, void*) { return JNI_VERSION_1_6; }

NATIVE(jlong, create)(JNIEnv* env, jobject, jint autoParticles, jstring cacheFolder, jstring codeFolder) {
    Engine::Options o;
    o.recorder.folder = text(env, cacheFolder);
    o.pipelineFile = text(env, codeFolder) + "/pipelines";
    o.autoParticles = uint32_t(std::max(autoParticles, 0));
    return reinterpret_cast<jlong>(new Host(o));
}

NATIVE(void, destroy)(JNIEnv*, jobject, jlong handle) { delete &host(handle); }

NATIVE(void, keepNotes)(JNIEnv* env, jobject, jstring file) { keepLog(text(env, file)); }

NATIVE(void, note)(JNIEnv* env, jobject, jstring line) { THEIA_LOGI("%s", text(env, line).c_str()); }

NATIVE(void, setSurface)(JNIEnv* env, jobject, jlong handle, jobject surface, jint width, jint height, jfloat pxPerDp) {
    ANativeWindow* window = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
    host(handle).setWindow(window, uint32_t(width), uint32_t(height), pxPerDp);
}

NATIVE(jstring, failure)(JNIEnv* env, jobject, jlong handle) {
    const std::string s = host(handle).failure();
    return s.empty() ? nullptr : env->NewStringUTF(s.c_str());
}

NATIVE(jint, read)(JNIEnv* env, jobject, jlong handle, jdoubleArray out) {
    return fill(env, host(handle).engine().published(), out);
}

// What changes on every frame, see NativeEngine.kt.
NATIVE(void, readClock)(JNIEnv* env, jobject, jlong handle, jdoubleArray out) {
    const FrameClock c = host(handle).engine().frameClock();
    const double values[] = {c.hours, c.endHours, c.force, double(c.hits), c.strength[0], c.strength[1], c.strength[2], c.strength[3]};
    env->SetDoubleArrayRegion(out, 0, std::size(values), values);
}

NATIVE(jlong, setParams)(JNIEnv* env, jobject, jlong handle, jfloat angle, jfloat velocity, jfloat massRatio, jfloat coreFraction,
                         jfloat cooling, jlong seed, jint particles, jboolean custom, jfloat x, jfloat y, jfloat z, jfloat vx,
                         jfloat vy, jfloat vz, jfloat targetSpin, jfloat impactorSpin, jboolean shockEngine, jboolean realRock, jboolean small,
                         jfloatArray bodies, jboolean picked) {
    ImpactParams p;
    p.angleDeg = angle;
    p.velocity = velocity;
    p.massRatio = massRatio;
    p.coreFraction = coreFraction;
    p.coolingBoost = cooling;
    p.seed = uint64_t(seed);
    p.particleCount = uint32_t(std::max(particles, 0));
    p.custom = custom;
    p.customPos = {x, y, z};
    p.customVel = {vx, vy, vz};
    p.targetSpin = targetSpin;
    p.impactorSpin = impactorSpin;
    p.shockEngine = shockEngine;
    p.measuredRock = realRock;
    if (small) p.totalMass = kSmallMass;
    // As PlacedBody in Scenes.kt gives them.
    constexpr size_t kNumbers = 10;
    std::vector<float> v(size_t(env->GetArrayLength(bodies)));
    env->GetFloatArrayRegion(bodies, 0, jsize(v.size()), v.data());
    for (size_t i = 0; i + kNumbers <= v.size(); i += kNumbers)
        p.bodies.push_back({BodyType(int(v[i])), v[i + 1], v[i + 2], {v[i + 3], v[i + 4], v[i + 5]}, {v[i + 6], v[i + 7], v[i + 8]}, uint32_t(std::max(v[i + 9], 0.0f))});
    return jlong(host(handle).engine().post([=](Engine& e) { e.setParams(p, picked); }));
}

NATIVE(void, command)(JNIEnv*, jobject, jlong handle, jint code, jdouble value) {
    host(handle).engine().post([=](Engine& e) { execute(e, Command(code), value); });
}

// Returns at once, so that whatever is asked for next comes after it. The capture belongs to the caller until writeRun().
NATIVE(jlong, captureRun)(JNIEnv*, jobject, jlong handle, jboolean present) {
    const auto c = std::make_shared<Capture>();
    if (host(handle).answers())
        host(handle).engine().post([=](Engine& e) {
            c->run = e.capture(present);
            c->state = e.published();
            c->done.set_value();
        });
    else
        c->done.set_value();
    return reinterpret_cast<jlong>(new std::shared_ptr<Capture>(c));
}

// These three take their time, so they are not for the main thread, and only one of them runs at a time.
NATIVE(jint, readRun)(JNIEnv* env, jobject, jlong captured, jdoubleArray out) {
    const Capture& c = **reinterpret_cast<std::shared_ptr<Capture>*>(captured);
    return taken(c) ? fill(env, c.state, out) : 0;
}

NATIVE(jint, writeRun)(JNIEnv* env, jobject, jlong captured, jstring path, jlong mostBytes) {
    const std::unique_ptr<std::shared_ptr<Capture>> c(reinterpret_cast<std::shared_ptr<Capture>*>(captured));
    if (!taken(**c)) return jint(RunFile::Failed);
    return jint(writeRun(text(env, path), std::move((*c)->run), written, uint64_t(mostBytes)));
}

NATIVE(jint, openRun)(JNIEnv* env, jobject, jlong handle, jstring path) {
    const auto run = std::make_shared<SavedRun>();
    if (const RunFile r = readRun(text(env, path), *run); r != RunFile::Ok) return jint(r);
    return jint(onRenderThread(host(handle), [run](Engine& e) { e.open(std::move(*run)); }) ? RunFile::Ok : RunFile::Failed);
}

NATIVE(jfloat, writeProgress)(JNIEnv*, jobject) { return written; }

NATIVE(void, setInsets)(JNIEnv*, jobject, jlong handle, jfloat left, jfloat top, jfloat right, jfloat bottom,
                        jfloat cornerRight, jfloat cornerBottom, jfloat namesLeft, jfloat namesBottom) {
    host(handle).engine().post([=](Engine& e) {
        e.setInsets(left, top, right, bottom, cornerRight, cornerBottom);
        e.setNames(namesLeft, namesBottom);
    });
}

NATIVE(void, setPxPerDp)(JNIEnv*, jobject, jlong handle, jfloat pxPerDp) {
    host(handle).engine().post([=](Engine& e) { e.setPxPerDp(pxPerDp); });
}

NATIVE(void, touchDown)(JNIEnv*, jobject, jlong handle, jfloat x, jfloat y) {
    host(handle).engine().post([=](Engine& e) { e.touchDown(x, y); });
}

NATIVE(void, touchMove)(JNIEnv*, jobject, jlong handle, jfloat x, jfloat y) {
    host(handle).engine().post([=](Engine& e) { e.touchMove(x, y); });
}

NATIVE(void, touchUp)(JNIEnv*, jobject, jlong handle, jfloat vx, jfloat vy, jboolean tapped) {
    host(handle).engine().post([=](Engine& e) { e.touchUp(vx, vy, tapped); });
}

NATIVE(void, pinch)(JNIEnv*, jobject, jlong handle, jfloat scale, jfloat dx, jfloat dy) {
    host(handle).engine().post([=](Engine& e) { e.pinch(scale, dx, dy); });
}

NATIVE(void, setConditions)(JNIEnv*, jobject, jlong handle, jint thermalStatus, jfloat displayHz) {
    host(handle).engine().post([=](Engine& e) {
        e.setThermal(thermalStatus);
        e.setDisplayHz(displayHz);
    });
}

NATIVE(jint, legendColor)(JNIEnv*, jobject, jint viewMode, jfloat position, jboolean iron) {
    return jint(theia::legendColor(uint32_t(viewMode), position, iron));
}

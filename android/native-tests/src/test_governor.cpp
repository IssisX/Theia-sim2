// Quality governor: pure logic, driven with synthetic frames.
#include "check.h"
#include "engine/governor.h"

#include <cmath>
#include <limits>
#include <utility>

using namespace theia;

namespace {

Governor::Input frame(double drawMs, bool simulating, int status = kThermalNone) {
    Governor::Input in;
    in.dt = 1.0 / 60;
    in.drawMs = drawMs;
    in.simulating = simulating;
    in.thermalStatus = status;
    return in;
}

Governor::Plan run(Governor& g, const Governor::Input& in, double seconds) {
    Governor::Plan p = g.plan();
    for (int i = 0; i < int(seconds * 60); ++i) p = g.update(in);
    return p;
}

}  // namespace

TEST("governor/load cuts resolution and solver budget") {
    Governor g;
    const Governor::Plan light = run(g, frame(1.0, true), 30);
    const Governor::Plan heavy = run(g, frame(24.0, true), 30);
    CHECK(light.renderScale == 1);
    CHECK(heavy.renderScale == Governor::kScales[0]);
    CHECK(heavy.solverMs * heavy.targetFps < light.solverMs * light.targetFps);
    CHECK(heavy.solverMs > 0);  // physics never starves
    // Also not where one frame takes far longer than planned: a quarter of it stays with physics.
    Governor slow;
    const double crawl = run(slow, frame(300.0, true), 30).solverMs;
    CHECK_NEAR(crawl / (crawl + 300.0), 0.25, 1e-6);
    // Back to every dot in one step, but not for a moment only. Not further than its slowest picture allows.
    CHECK(run(g, frame(1.0, true), 2).renderScale == Governor::kScales[0]);
    CHECK(run(g, frame(1.0, true), 3).renderScale == 1);
    run(g, frame(24.0, true), 30);
    CHECK(run(g, frame(1.0, true), 1).renderScale == Governor::kScales[0]);
    run(g, frame(5.0, true), 0.1);
    int steps = 0;
    float now = Governor::kScales[0];
    for (int i = 0; i < 60 * 5; ++i) {
        const float next = g.update(frame(1.0, true)).renderScale;
        CHECK(next <= Governor::kScales[3]);  // 5 ms there would be 16 with every dot
        steps += next != std::exchange(now, next);
    }
    CHECK(steps == 1);
}

TEST("governor/planets stay sharp, however much there is to draw and however fuzzy the rest is") {
    constexpr float kSharp = Governor::kScales[Governor::kSharp], kCoarsest = Governor::kScales[0];
    Governor g;
    Governor::Input in = frame(24.0, true);
    in.glow = 0;
    Governor::Plan p = run(g, in, 30);
    CHECK(p.renderScale == kSharp);
    CHECK(p.glowScale == kSharp);  // a coarser one would save next to nothing
    in.glow = 0.1f;  // costs with every pixel, so it gives way, alone
    p = run(g, in, 30);
    CHECK(p.renderScale == kSharp);
    CHECK(p.glowScale == kCoarsest);
    in.glow = 1;  // nothing else is left
    p = run(g, in, 0.1);
    CHECK(p.renderScale == kCoarsest);
    CHECK(p.glowScale == kCoarsest);
    in.glow = 0;
    p = run(g, in, 0.1);
    CHECK(p.renderScale == kSharp);
    CHECK(p.glowScale == kSharp);
}

TEST("governor/part of the GPU is for drawing and physics together") {
    Governor g;
    Governor::Input in = frame(3.0, true);
    const double all = run(g, in, 5).solverMs + 3.0;
    in.share = 0.7;
    const Governor::Plan part = run(g, in, 5);
    CHECK_NEAR((part.solverMs + 3.0) / all, 0.7, 1e-6);
    CHECK(part.duty == 1.0f);  // which is about heat alone
}

TEST("governor/a warm phone runs at full speed") {
    for (int status : {kThermalNone, kThermalLight, kThermalModerate}) {
        Governor g;
        const Governor::Plan p = run(g, frame(3.0, true, status), 600);
        CHECK(p.duty == 1.0f && p.targetFps == 60 && !p.halt);
        CHECK(run(g, frame(3.0, false, status), 1).targetFps == 120);
    }
}

TEST("governor/severe heat slows physics gently and it settles") {
    Governor g;
    const double full = run(g, frame(3.0, true), 1).solverMs;
    const Governor::Plan early = run(g, frame(3.0, true, kThermalSevere), 5);
    CHECK(early.duty > 0.85f && early.duty < 0.95f && early.targetFps == 40 && !early.halt);
    const Governor::Plan later = run(g, frame(3.0, true, kThermalSevere), 10);
    CHECK(later.duty < 0.75f && later.duty > 0.65f);
    // Cooler, but still warm: back to full speed, so slowly that it settles.
    const Governor::Plan held = run(g, frame(3.0, true, kThermalModerate), 10);
    CHECK_NEAR(held.duty, later.duty + 0.04, 1e-3);
    CHECK(held.solverMs < full);
    CHECK(run(g, frame(3.0, true, kThermalModerate), 300).duty == 1.0f);
    run(g, frame(3.0, true, kThermalSevere), 15);
    CHECK(run(g, frame(3.0, true, kThermalLight), 5).duty < 0.85f);
    CHECK(run(g, frame(3.0, true, kThermalLight), 20).duty == 1.0f);
    CHECK_NEAR(run(g, frame(3.0, true, kThermalSevere), 300).duty, 0.50, 1e-3);  // never slower than this
}

TEST("governor/physics that lags behind gets the time of pictures nobody would miss, and heat holds both together") {
    const struct { const char* name; int status; double duty, share; } phones[] = {
        {"cool", kThermalNone, 1, 1}, {"severe heat", kThermalSevere, 0.5, 1}, {"critical heat", kThermalCritical, 0.25, 1}, {"part of the GPU", kThermalNone, 1, 0.7}};
    for (const auto& phone : phones)
        for (double stir : {5.0, 1000.0}) {
            Governor g;
            // 17 ms for a picture: 250,000 particles of two small worlds on a hot Galaxy Z Fold 6.
            Governor::Input in = frame(17.0, true, phone.status);
            in.share = phone.share;
            in.hand = true;  // a finger turns the scene
            const Governor::Plan turned = run(g, in, 60);
            in.hand = false;
            in.behind = true;
            in.stir = stir;
            const Governor::Plan p = run(g, in, 60);
            const bool full = phone.share * phone.duty == 1;  // nothing speaks against using all of the GPU
            CHECK(p.full == full && !turned.full);
            const double all = 1000 * (full ? 1 : 0.95 * phone.share * phone.duty), used = (17.0 + p.solverMs) * p.targetFps;
            std::printf("    %s, %s: %.0f pictures and %.0f ms of physics in a second, %.0f of %.0f ms in all\n", phone.name, stir < 100 ? "calm" : "moving",
                        p.targetFps, p.solverMs * p.targetFps, used, all);
            CHECK(used <= all * 1.001);
            CHECK(p.solverMs * p.targetFps > (stir < 100 ? 0.49 : 0.32) * all);
            in.hand = true;  // at once
            CHECK(g.update(in).targetFps == turned.targetFps);
            in.hand = false;
            CHECK(run(g, in, 0.5).targetFps == turned.targetFps);  // and not back and forth between two moves
            CHECK(run(g, in, 1).targetFps == p.targetFps);
        }
    // Physics that has time to spare, and a replay, do not let pictures heat the phone either.
    for (const auto& phone : phones)
        for (bool simulating : {true, false}) {
            Governor g;
            Governor::Input in = frame(17.0, simulating, phone.status);
            in.share = phone.share;
            in.stir = 5;
            const Governor::Plan p = run(g, in, 60);
            const double all = 1000 * 0.95 * phone.share * phone.duty, used = (17.0 + (simulating ? p.solverMs : 0)) * p.targetFps;
            std::printf("    %s, %s: %.0f pictures in a second, %.0f of %.0f ms in all\n", phone.name, simulating ? "keeping up" : "a replay", p.targetFps, used, all);
            CHECK(used <= all * 1.001);
            CHECK(17.0 * p.targetFps > 0.35 * all);
        }
    // Cheap pictures keep coming, and a cost that wavers does not make them come and go.
    Governor g;
    Governor::Input in = frame(3.0, true);
    in.behind = true;
    in.stir = 1000;
    CHECK(run(g, in, 5).targetFps == 60);
    float last = 0;
    int changes = 0;
    for (int i = 0; i < 3000; ++i) {
        in.drawMs = 16.0 + 0.6 * std::sin(i * 0.05);
        const float now = g.update(in).targetFps;
        changes += last && now != last;
        last = now;
    }
    CHECK(changes <= 2);
}

TEST("governor/fewer pictures make things move faster, and that does not bring the pictures back") {
    // How fast things move goes with the time that physics gets.
    int fewer = 0;
    for (double ms = 4; ms < 30; ms *= 1.15)
        for (double speed = 20; speed < 1000; speed *= 1.1) {
            Governor g;
            Governor::Input in = frame(ms, true);
            in.behind = true;
            in.stir = speed / 2;
            Governor::Plan p = g.plan();
            int changes = 0;
            for (int i = 0; i < 60 * 40; ++i) {
                const Governor::Plan next = g.update(in);
                changes += i > 60 * 10 && next.targetFps != p.targetFps;
                p = next;
                in.stir += (speed * p.solverMs * p.targetFps / 1000 - in.stir) * 0.05;
            }
            fewer += ms < 9 && p.targetFps == 30;
            CHECK(changes == 0);
        }
    CHECK(fewer > 50);  // and there are such cases
}

TEST("governor/pictures come at an even beat, also on a display that stays at 60 refreshes a second") {
    for (float refreshes : {0.0f, 60.0f, 120.0f}) {
        Governor g;
        Governor::Input in = frame(14, true);
        in.behind = true;
        in.stir = 1000;
        in.refreshHz = refreshes;
        const Governor::Plan p = run(g, in, 5);
        CHECK(p.displayFps == 40);  // so it is asked for 120
        CHECK(p.targetFps == (refreshes == 60 ? 30 : 40));
        CHECK_NEAR((14 + p.solverMs) * p.targetFps, 1000, 1);  // physics gets what that leaves
        in.refreshHz = 120;  // it has followed
        CHECK(g.update(in).targetFps == 40);
        in.refreshHz = 60;
        in.drawMs = 6;
        CHECK(run(g, in, 1).targetFps == 60);
        in.drawMs = 20;
        CHECK(run(g, in, 5).targetFps == 30);
    }
}

TEST("governor/critical heat slows at once, an emergency stops") {
    Governor g;
    const Governor::Plan critical = run(g, frame(3.0, true, kThermalCritical), 5);
    CHECK_NEAR(critical.duty, 0.25, 1e-3);
    CHECK(critical.targetFps == 30 && !critical.halt);
    CHECK(run(g, frame(3.0, true, kThermalSevere), 5).duty <= critical.duty);  // no way up while it is hot
    const Governor::Plan stop = run(g, frame(3.0, true, kThermalEmergency), 1);
    CHECK(stop.halt && stop.solverMs == 0);
    CHECK(!run(g, frame(3.0, true), 1).halt);
}

TEST("governor/constant input never flaps") {
    for (bool simulating : {true, false})
        for (double base = 0.2; base < 30.0; base *= 1.07) {
            // Open loop (fixed cost) and closed loop (cost follows the chosen resolution).
            for (bool closed : {false, true}) {
                Governor g;
                Governor::Plan p = g.plan();
                int late = 0, reversals = 0, direction = 0;
                for (int i = 0; i < 60 * 90; ++i) {
                    const double s = p.renderScale / Governor::kScales[2];
                    const Governor::Plan next = g.update(frame(closed ? base * s * s : base, simulating));
                    if (next.renderScale != p.renderScale || next.targetFps != p.targetFps) late += i > 60 * 40;
                    if (next.renderScale != p.renderScale) {
                        const int d = next.renderScale > p.renderScale ? 1 : -1;
                        reversals += direction && d != direction;
                        direction = d;
                    }
                    p = next;
                }
                if (late || reversals)
                    std::printf("    flaps: sim %d closed %d base %.2f ms\n", simulating, closed, base);
                CHECK(late == 0);
                CHECK(reversals == 0);
            }
        }
}

TEST("governor/pictures keep every dot unless they would stutter, and always where that is wanted") {
    // What a picture costs goes with its dots. A Galaxy Z Fold 6 took for one with every dot, as told by its reports or worked out from
    // them: 14 to 27 ms for eight planets after their crash, 10 to 23 ms for stars, 122 ms for a hole beside a star with APK 263.
    const auto watch = [](Governor& g, Governor::Input in, double ms, double seconds, int* changes = nullptr) {
        Governor::Plan p = g.plan();
        in.simulating = in.behind = true;
        for (double t = 0; t < seconds; t += 1.0 / p.targetFps) {
            in.drawMs = ms * (0.15 + 0.85 * p.renderScale * p.renderScale);
            in.dt = std::min(1.0 / p.targetFps, 0.1);  // as the engine tells it
            const Governor::Plan next = g.update(in);
            if (changes && t > seconds / 2) *changes += next.renderScale != p.renderScale || next.targetFps != p.targetFps;
            p = next;
        }
        return p;
    };
    for (bool every : {false, true})
        for (bool stars : {false, true})
            for (int status : {kThermalNone, kThermalSevere})
                for (double ms = 2; ms < 125; ms *= 1.1)
                    for (double stir : {5.0, 1000.0}) {
                        Governor::Input in;
                        in.every = every;
                        in.stars = stars;
                        in.glow = stars ? 1 : 0;
                        in.thermalStatus = status;
                        in.stir = stir;
                        Governor g;
                        int changes = 0;
                        const Governor::Plan p = watch(g, in, ms, 120, &changes);
                        const double cost = ms * (0.15 + 0.85 * p.renderScale * p.renderScale), rate = p.targetFps;
                        if (stars && stir < 100 && std::fmod(std::log(ms / 2) / std::log(1.1) + 0.01, 6) < 0.1)
                            std::printf("    %s%s, %5.1f ms with every dot: %4.1f pictures/s at %.2f, physics %.0f ms/s\n", every ? "full sharpness" : "as it fits", status ? ", hot" : "",
                                        ms, rate, p.renderScale, p.solverMs * rate);
                        CHECK(changes == 0);
                        CHECK(p.glowScale == p.renderScale);
                        CHECK(p.renderScale >= Governor::kScales[every ? 5 : stars ? Governor::kSoft : Governor::kSharp]);
                        if (!status) {
                            CHECK(ms > (stir < 100 ? 30 : 20) || p.renderScale == 1);
                            // Where things move by less than a dot in between, 12 a second look like more.
                            CHECK(rate >= (every || !stars ? std::min(500 / cost / 1.5, stir < 100 ? 15.0 : 20.0) : stir < 100 ? 12 : ms < 55 ? 20 : 10));
                        }
                        // There are never fewer than 5 a second. Where even they take too long, a part of the time stays with physics.
                        CHECK(rate == 5 || (cost + p.solverMs) * rate < 1001);
                        CHECK(p.solverMs * rate > (rate == 5 ? 5 * cost / 3 * 0.49 : (stir < 100 ? 499 : 332) * (status ? 0.4 : 1)));
                    }
    Governor g;
    Governor::Input in;
    in.stars = true;
    CHECK(watch(g, in, 122, 20).renderScale < 0.7);
    in.every = true;
    CHECK(g.update(in).renderScale == 1);  // at once
    CHECK(watch(g, in, 122, 20).renderScale == 1);
    in.every = false;
    CHECK(watch(g, in, 122, 20).renderScale < 0.7);
    CHECK(watch(g, in, 15, 40).renderScale == 1);  // the hole is far away again
}

TEST("governor/pictures that take now more, now less do not swing between sharp and coarse, and are sharp again soon after") {
    for (bool stars : {false, true})
        for (double stir : {10.0, 1000.0})
            for (double period : {3.0, 7.0, 15.0}) {
                double most = 0;
                for (double ms = 8; ms < 80; ms *= 1.15) {
                    Governor g;
                    Governor::Input in;
                    in.simulating = in.behind = true;
                    in.stars = stars;
                    in.glow = stars ? 1 : 0;
                    in.drawShare = 0.85;
                    in.stir = stir;
                    Governor::Plan p = g.plan();
                    const auto play = [&](double seconds, double share, double swing) {
                        int changes = 0;
                        for (double t = 0; t < seconds; t += 1.0 / p.targetFps) {
                            in.dt = std::min(1.0 / p.targetFps, 0.1);
                            in.drawMs = ms * share * (1 + swing * std::sin(6.2832 * t / period)) * (0.15 + 0.85 * p.renderScale * p.renderScale);
                            const Governor::Plan next = g.update(in);
                            changes += next.renderScale != p.renderScale;
                            p = next;
                        }
                        return changes / seconds * 60;
                    };
                    most = std::max(most, play(120, 1, 0.5));
                    play(6, 10 / ms, 0);  // the heavy moment is over
                    CHECK(p.renderScale == 1);
                }
                std::printf("    %s, %4.0f dots/s, every %2.0f s: at most %.1f changes a minute\n", stars ? "stars" : "planets", stir, period, most);
                CHECK(most < 16);
            }
}

TEST("governor/stars that only boil while they wait for START leave the GPU half of its time, hot or slow") {
    for (int status : {kThermalNone, kThermalSevere, kThermalCritical})
        for (double share : {1.0, 0.5})
            for (double ms : {2.0, 20.0, 40.0, 80.0, 100.0, 140.0}) {
                Governor g;
                Governor::Input in = frame(ms / 3, false, status);
                in.stars = true;
                in.share = share;
                const Governor::Plan moving = run(g, in, 200);
                Governor::Input rests = in;
                rests.rests = rests.boils = true;
                rests.stillMs = ms;
                const Governor::Plan p = run(g, rests, 1);
                CHECK(p.still && p.dozes && p.targetFps <= 20);
                CHECK(p.targetFps * ms < 501 * share * p.duty && (p.targetFps == 20 || p.targetFps * ms > 499 * share * p.duty));
                const Governor::Plan again = g.update(in);  // as if there had been no rest
                CHECK(!again.still && !again.dozes && again.targetFps == moving.targetFps && again.renderScale == moving.renderScale && again.glowScale == moving.glowScale);
            }
}

TEST("governor/a star at rest keeps every dot on a GPU that slows down when idle, and gives them up once where it is too slow") {
    // A phone's GPU runs at a quarter to all of its speed, as much as keeps it busy for 60 to 80 % of the time.
    const auto rest = [](Governor& g, double work, double seconds, double& speed, int& changes) {
        Governor::Plan p = g.plan();
        for (double t = 0; t < seconds; t += 1.0 / p.targetFps) {
            const double ms = (p.still ? 1.0 : 0.5) * work / speed, busy = ms * p.targetFps / 1000;
            speed = std::clamp(speed * (busy < 0.6 ? 0.9 : busy > 0.8 ? 1.2 : 1.0), 0.25, 1.0);
            Governor::Input in = frame(0.5 * work / speed, false);
            in.dt = std::min(1.0 / p.targetFps, 0.1);
            in.stars = in.rests = in.boils = true;
            in.stillMs = work / speed;
            const Governor::Plan next = g.update(in);
            changes += next.still != p.still;
            p = next;
        }
        return p;
    };
    for (double work : {5.0, 15.0, 30.0, 60.0}) {
        Governor g;
        double speed = 1;
        int changes = 0;
        const Governor::Plan p = rest(g, work, 60, speed, changes);
        std::printf("    %2.0f ms at full speed: %4.1f pictures/s with every dot, at %3.0f %% of the speed, %2.0f %% of the time\n", work, p.targetFps, 100 * speed,
                    p.targetFps * work / speed / 10);
        CHECK(p.still && changes == 1);
        CHECK(p.targetFps * work / speed < 510);
    }
    // One that gets slower and slower and recovers after that.
    Governor g;
    double speed = 1;
    int changes = 0;
    for (double work : {30.0, 60.0, 90.0, 200.0, 90.0, 60.0, 30.0}) {
        const Governor::Plan p = rest(g, work, 60, speed, changes);
        CHECK(p.targetFps * (p.still ? 1.0 : 0.5) * work / speed < 510);
    }
    CHECK(!g.plan().still && changes == 2);  // no going back and forth
    g.update(frame(15, false));  // something moves
    CHECK(rest(g, 30, 1, speed, changes).still);
    // The first pictures of all take longer than any after them.
    Governor fresh;
    speed = 1;
    CHECK(!rest(fresh, 400, 1, speed, changes).still);
    CHECK(rest(fresh, 30, 5, speed, changes).still);
    // Unless every dot is wanted: also from a star that has already lost some.
    Governor asked;
    Governor::Input wants = frame(100, false);
    wants.stars = wants.rests = wants.boils = true;
    wants.stillMs = 400;
    CHECK(!run(asked, wants, 1).still);
    wants.every = true;
    const Governor::Plan whole = asked.update(wants);
    CHECK(whole.still && whole.dozes && whole.targetFps * wants.stillMs < 510);
    wants.every = false;
    CHECK(!run(asked, wants, 1).still);
}

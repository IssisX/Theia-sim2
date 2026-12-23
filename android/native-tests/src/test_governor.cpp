// Quality governor: pure logic, driven with synthetic frames.
#include "check.h"
#include "engine/governor.h"

using namespace theia;

namespace {

Governor::Input frame(double drawMs, bool simulating, int status = 0, float headroom = 0) {
    Governor::Input in;
    in.dt = 1.0 / 60;
    in.drawMs = drawMs;
    in.simulating = simulating;
    in.thermalStatus = status;
    in.thermalHeadroom = headroom;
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
    const Governor::Plan heavy = run(g, frame(14.0, true), 30);
    CHECK(heavy.renderScale < light.renderScale);
    CHECK(heavy.renderScale == Governor::kScales[0]);
    CHECK(heavy.solverMs < light.solverMs);
    CHECK(heavy.solverMs > 0);  // physics never starves
    // Also not where one frame takes far longer than planned: a quarter of it stays with physics.
    Governor slow;
    const double crawl = run(slow, frame(300.0, true), 30).solverMs;
    CHECK_NEAR(crawl / (crawl + 300.0), 0.25, 1e-6);
    CHECK(run(g, frame(1.0, true), 3).renderScale <= Governor::kScales[1]);  // recovers one notch at a time
    CHECK(run(g, frame(1.0, true), 60).renderScale == light.renderScale);
}

TEST("governor/heat cuts fast and recovers slowly") {
    Governor g;
    const Governor::Plan cool = run(g, frame(3.0, true), 20);
    CHECK_NEAR(cool.duty, 1.0, 1e-3);
    const Governor::Plan severe = run(g, frame(3.0, true, kThermalSevere), 4);
    CHECK(severe.duty < 0.4f && severe.targetFps == 40 && !severe.halt);
    CHECK(severe.solverMs < cool.solverMs);
    const Governor::Plan after = run(g, frame(3.0, true), 4);
    CHECK(after.duty < 0.7f);  // the same 4 s only wins back part of it
    CHECK(run(g, frame(3.0, true), 60).duty > 0.99f);
    CHECK(run(g, frame(3.0, true, kThermalModerate), 20).duty < 0.61f);
    CHECK(run(g, frame(3.0, true, kThermalCritical), 20).targetFps == 30);
    const Governor::Plan stop = run(g, frame(3.0, true, kThermalEmergency), 1);
    CHECK(stop.halt && stop.solverMs == 0);
    Governor warm;
    CHECK(run(warm, frame(3.0, true, 0, 0.95f), 20).duty < 0.75f);  // headroom warns ahead of status
}

TEST("governor/constant input never flaps") {
    for (bool simulating : {true, false})
        for (double base = 0.2; base < 30.0; base *= 1.07) {
            // Open loop (fixed cost) and closed loop (cost follows the chosen resolution).
            for (bool closed : {false, true}) {
                Governor g;
                Governor::Plan p = g.plan();
                p.renderScale = Governor::kScales[2];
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

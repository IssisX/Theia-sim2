// Display clock: the picture has to move evenly whatever the solver manages per frame.
#include <algorithm>
#include <cstdint>

#include "check.h"
#include "engine/pacer.h"

using namespace theia;

namespace {

// A solver whose cycles consist of slices, a few of which fit into one frame's budget.
struct Solver {
    double sliceMs = 1.7, budgetMs = 11;
    int slices = 14, done = 0;  // of the cycle it works on
    long cycles = 0;            // handed over
    double value = 0;           // shown value of something that grows by one per cycle
    double jitter = 0;          // relative, per slice
    uint32_t random = 1;

    double noise() {
        random = random * 1664525u + 1013904223u;
        return double(random >> 8) / double(1u << 24) * 2 - 1;
    }
    double progress() const { return double(done) / slices; }

    // One frame, the way Engine::recordSolver drives it. Returns how far the picture moved, in cycles.
    double frame(Pacer& p, double dt, double asked) {
        const double from = double(cycles) + progress(), shown = shownPhase(p);
        double spent = 0;
        bool limited = false;
        p.begin(dt, asked);
        while (true) {
            for (; done < slices; ++done) {
                const double cost = sliceMs * (1 + jitter * noise());
                // Like the engine: a frame gets at least one slice done.
                if ((limited = spent > 0 && spent + cost > budgetMs)) break;
                spent += cost;
            }
            if (limited || !p.wantsCycle()) break;
            p.handOver();
            done = 0;
            ++cycles;
        }
        p.end(progress(), double(cycles) + progress() - from, spent / budgetMs, limited);
        value += (double(cycles) - value) * p.fresh();
        return shownPhase(p) - shown;
    }
    double shownPhase(const Pacer& p) const { return double(cycles) - 2 + p.shown(); }
};

struct Motion { double mean = 0, spread = 0, least = 1e9, most = 0, valueLeast = 1e9, valueMost = 0, lag = 0; };
Motion watch(Solver& s, Pacer& p, double dt, double asked, int frames) {
    std::vector<double> v;
    Motion m;
    for (int i = 0; i < frames; ++i) {
        const double before = s.value;
        v.push_back(s.frame(p, dt, asked));
        m.valueLeast = std::min(m.valueLeast, s.value - before);
        m.valueMost = std::max(m.valueMost, s.value - before);
        // Colors run half a cycle ahead: they reach the latest one when the next one is due.
        m.lag = std::max(m.lag, std::abs(s.value - s.shownPhase(p) - Pacer::kSlack));
    }
    for (double x : v) {
        m.mean += x / frames;
        m.least = std::min(m.least, x);
        m.most = std::max(m.most, x);
    }
    for (double x : v) m.spread += (x - m.mean) * (x - m.mean) / frames;
    m.spread = std::sqrt(m.spread) / m.mean;
    return m;
}

constexpr double kFrame = 1.0 / 60;

}  // namespace

TEST("pacer/keeps the asked pace exactly while the solver can") {
    for (double asked : {0.7, 6.0, 25.0, 90.0, 400.0}) {
        Solver s;
        s.sliceMs = 0.05;
        Pacer p;
        watch(s, p, kFrame, asked, 60);
        const Motion m = watch(s, p, kFrame, asked, 600);
        CHECK_NEAR(m.mean * 60 / asked, 1.0, 1e-9);
        CHECK(m.spread < 1e-9);
        CHECK(m.lag < 1e-9 * double(s.cycles));  // colors are interpolated exactly like positions
    }
}

TEST("pacer/moves evenly when the solver cannot keep up") {
    for (int slices : {3, 9, 14, 40, 200})
        for (double jitter : {0.0, 0.3}) {
            Solver s;
            s.slices = slices;
            s.jitter = jitter;
            Pacer p;
            watch(s, p, kFrame, 500, 240);
            const long before = s.cycles;
            const Motion m = watch(s, p, kFrame, 500, 1800);
            // Six slices fit into a frame; none of that is left unused.
            const double possible = 6.0 * 1800 / slices;
            CHECK_NEAR(double(s.cycles - before) / possible, 1.0, jitter > 0 ? 0.06 : 0.02);
            CHECK(m.spread < 0.08);
            CHECK(m.least > 0.7 * m.mean && m.most < 1.3 * m.mean);
            CHECK(m.valueMost < 1.6 * m.mean && m.lag < 1.6);
        }
}

TEST("pacer/never leaves the known way") {
    Solver s;
    Pacer p;
    for (int i = 0; i < 6000; ++i) {
        // Pace, budget and frame time change abruptly.
        const double asked = i % 700 < 350 ? 12 : 200;
        s.budgetMs = i % 1100 < 500 ? 11 : 3;
        const double moved = s.frame(p, i % 90 == 0 ? 0.1 : kFrame, asked);
        CHECK(p.shown() >= 0 && p.shown() <= 2);
        CHECK(moved >= -1e-9);
    }
    // A solver that is told to stop brings the picture to rest.
    s.budgetMs = 1e-9;
    s.slices = 1 << 30;
    watch(s, p, kFrame, 30, 600);
    CHECK(watch(s, p, kFrame, 30, 60).mean < 1e-3);
}

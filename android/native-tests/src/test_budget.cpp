// Who gets the GPU's time while physics cannot keep up: a pretend phone, driven by the app's own governor, budget and
// pacer the way Engine::frame drives them.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iterator>
#include <random>
#include <vector>

#include "check.h"
#include "engine/budget.h"
#include "engine/governor.h"
#include "engine/pacer.h"

using namespace theia;

namespace {

// Milliseconds a Galaxy Z Fold 6 took for 150,000 particles 2.5 hours after the start of a crash (APK 168), and the
// particles in a piece, 0 = all.
struct Pass { double ms; uint32_t least; };
constexpr Pass kOnce[] = {{0.31, 0}, {0.35, 0}, {12.45, 65536}, {23.06, 32768}, {51.46, 16384}, {24.27, 4096}, {6.19, 0}, {2.8, 0}};
constexpr Pass kEachStep[] = {{0.99, 0}, {2.51, 4096}, {9.96, 4096}, {0.51, 0}};
constexpr uint32_t kParticles = 150000;
constexpr int kSteps = 4;

struct Phone {
    double drawMs = 18.4;   // for a picture
    bool stars = false;     // which cost with their dots, and that much where rims are fine
    double rough = 0.35;    // how much pieces of a pass differ, relative
    double others = 0;      // share of the time that the display and other apps take
    int status = kThermalModerate;

    struct Seen { double pictures = 0, physics = 0, idle = 0, late = 0, uneven = 0; };  // per second, ms per second, share, share, relative
    Seen run(double seconds) const {
        struct Frame { double done, expected, draw; std::vector<std::array<double, 3>> pieces; };
        std::vector<Pass> cycle(std::begin(kOnce), std::end(kOnce));
        for (int i = 0; i < kSteps; ++i) cycle.insert(cycle.end(), std::begin(kEachStep), std::end(kEachStep));
        std::vector<double> cost(cycle.size());  // nanoseconds per particle, as far as the app knows
        double whole = 0, before = 0;
        for (size_t i = 0; i < cycle.size(); ++i) cost[i] = cycle[i].ms * 1e6 / kParticles;

        Governor governor;
        Budget budget;
        Pacer pacer;
        std::mt19937 random(7);
        std::lognormal_distribution<double> differs(-rough * rough / 2, rough), wavers(-0.0008, 0.04);
        std::deque<Frame> under;  // way, oldest first
        size_t at = 0;
        uint32_t done = 0;
        long cycles = 0;
        double now = 0, due = 0, last = -1, free = 0, known = drawMs, shown = 0, seenAt = 0;
        const double start = 3000, end = start + seconds * 1000, refresh = 1000.0 / 120;
        Seen seen;
        std::vector<double> moves;
        for (const Pass& p : cycle) whole += p.ms;
        const auto phase = [&] { return double(cycles) + (before + cycle[at % cycle.size()].ms * done / kParticles * (at < cycle.size())) / whole; };
        while (now < end) {
            if (under.size() == 2) {
                const Frame f = under.front();
                under.pop_front();
                now = std::max(now, f.done);
                double took = f.draw;
                std::vector<double> time(cycle.size()), count(cycle.size());
                for (const auto& [pass, ns, n] : f.pieces) {
                    time[size_t(pass)] += ns;
                    count[size_t(pass)] += n;
                    took += ns * 1e-6;
                }
                for (size_t i = 0; i < cycle.size(); ++i)
                    if (count[i] > 0) cost[i] += (time[i] / count[i] - cost[i]) * 0.25;
                known += (f.draw - known) * std::clamp((f.done - seenAt) / 110, 0.15, 0.5);
                seenAt = f.done;
                if (f.expected > 0) budget.correct((took - f.expected) * 1e6);
            }
            const double dt = last < 0 ? 1.0 / 60 : (now - last) * 1e-3;
            last = now;
            Governor::Input in;
            in.dt = dt;
            in.drawMs = known;
            in.simulating = true;
            in.thermalStatus = status;
            in.behind = pacer.behind();
            in.stir = stars ? 10 : 1000;
            in.stars = stars;
            const Governor::Plan plan = governor.update(in);
            const double period = 1000.0 / plan.targetFps, slower = 1 / (1 - others);

            Frame f;
            const double fine = plan.renderScale / Governor::kScales[Governor::kStarry];
            f.draw = drawMs * (stars ? 0.15 + 0.85 * fine * fine : 1) * wavers(random) * slower;
            const double begun = std::max(now, free), ready = begun + f.draw;
            const bool counts = now > start;
            if (counts) {
                seen.idle += begun - free;
                ++seen.pictures;
                seen.late += ready - now > period * (plan.full ? 1.3 : 0.9);
            }
            if (plan.full && (under.empty() || under.back().done <= now)) {
                budget.ranDry();
                if (!under.empty()) under.back().expected = 0;
            }
            budget.begin(plan.solverMs * 1e6);
            free = ready;
            const double from = phase();
            bool limited = false;
            pacer.begin(dt, 1000);  // as fast as it can
            while (true) {
                while (at < cycle.size()) {
                    const uint32_t left = kParticles - done, least = std::min(cycle[at].least ? cycle[at].least : left, left);
                    const uint32_t n = budget.left() ? budget.admit(left, least, cost[at]) : 0;
                    if ((limited = n == 0)) break;
                    double ns = 0;
                    for (uint32_t i = 0; i < n; i += least) ns += cycle[at].ms * 1e6 * std::min(least, n - i) / kParticles * differs(random) * slower;
                    budget.spend(cost[at] * n);
                    f.pieces.push_back({double(at), ns, double(n)});
                    free += ns * 1e-6;
                    if (counts) seen.physics += ns * 1e-6 / slower;
                    done += n;
                    if (done == kParticles) {
                        before += cycle[at].ms;
                        done = 0;
                        ++at;
                    }
                }
                if (limited || !pacer.wantsCycle()) break;
                pacer.handOver();
                ++cycles;
                at = 0;
                before = 0;
            }
            pacer.end((phase() - double(cycles)), phase() - from, budget.load(), limited);
            budget.end();
            const double here = double(cycles) - 2 + pacer.shown();
            if (counts) moves.push_back(here - shown);
            shown = here;
            f.expected = budget.spent() * 1e-6 + known;
            f.done = free;
            under.push_back(f);
            // The next refresh of the display at which a picture is due.
            due = now - due > period ? now + period : due + period;
            now = std::max(std::ceil((due - 2) / refresh), std::floor(now / refresh) + 1) * refresh;
        }
        double mean = 0, spread = 0;
        for (double m : moves) mean += m / double(moves.size());
        for (double m : moves) spread += (m - mean) * (m - mean) / double(moves.size());
        seen.uneven = std::sqrt(spread) / mean;
        seen.idle /= seconds * 1000;
        seen.late /= seen.pictures;
        seen.pictures /= seconds;
        seen.physics /= seconds;
        return seen;
    }
};

}  // namespace

TEST("budget/the GPU has no pauses while physics lags, and pictures still come in time") {
    for (double drawMs : {8.4, 14.0, 18.4, 26.0})
        for (double others : {0.0, 0.1}) {
            Phone phone;
            phone.drawMs = drawMs;
            phone.others = others;
            const Phone::Seen s = phone.run(60);
            std::printf("    %4.1f ms a picture, others take %2.0f %%: %.0f pictures/s, physics %.0f ms/s, idle %.1f %%, too late %.1f %%, steps between pictures differ by %.0f %%\n",
                        drawMs, others * 100, s.pictures, s.physics, s.idle * 100, s.late * 100, s.uneven * 100);
            CHECK(s.idle < 0.03);
            CHECK(s.late < 0.03);
            CHECK(s.physics > 300);
        }
}

TEST("budget/pictures of stars come often enough to look like motion, whatever one costs") {
    for (double drawMs : {8.0, 25.0, 40.0, 61.0}) {  // the last one: a black hole beside a star with APK 263, 5 pictures per second then
        Phone phone;
        phone.drawMs = drawMs;
        phone.stars = true;
        const Phone::Seen s = phone.run(60);
        std::printf("    %4.1f ms a picture: %.0f pictures/s, physics %.0f ms/s, idle %.1f %%, too late %.1f %%, steps between pictures differ by %.0f %%\n", drawMs,
                    s.pictures, s.physics, s.idle * 100, s.late * 100, s.uneven * 100);
        CHECK(s.pictures > (drawMs < 60 ? 19 : 14));
        CHECK(s.physics > 450);
        CHECK(s.idle < 0.03);
    }
}

TEST("budget/pieces of any size come out even over the frames") {
    Budget b;
    // 11 ms a frame for pieces of 5 ms: two in most frames, now and then a third.
    double all = 0;
    for (int i = 0; i < 1000; ++i) {
        b.begin(11e6);
        while (const uint32_t n = b.left() ? b.admit(1000, 1, 5e6) : 0) {
            CHECK(n <= 3);
            b.spend(n * 5e6);
            all += n * 5;
        }
        b.end();
    }
    CHECK_NEAR(all, 11000, 11);
    // One far larger than a frame's time is paid for by the frames after it.
    all = 0;
    for (int i = 0; i < 1000; ++i) {
        b.begin(11e6);
        if (b.admit(1, 1, 45e6)) {
            b.spend(45e6);
            all += 45;
        }
        b.end();
    }
    CHECK_NEAR(all, 11000, 60);
    b.begin(0);  // too hot
    CHECK(!b.admit(1, 1, 1) && !b.left());
    b.once(10e6);  // out of sight: what was before does not count
    CHECK(b.admit(100, 1, 1e6) == 10);
}

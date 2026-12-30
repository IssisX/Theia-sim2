// Who gets the GPU's time while physics cannot keep up, and when its pictures appear: a pretend phone, driven by the app's own
// governor, budget, pacer, clock and moments the way Engine::frame drives them.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iterator>
#include <random>
#include <vector>

#include "check.h"
#include "engine/budget.h"
#include "engine/governor.h"
#include "engine/gpu_clock.h"
#include "engine/moments.h"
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
    double hz = 120;        // of the display
    bool hand = false;      // a finger is on the scene
    double (*picture)(double) = [](double) { return 1.0; };  // how many times longer a picture takes, by the second
    double (*physics)(double) = [](double) { return 1.0; };  // and a piece of physics

    static constexpr int kImages = 5, kKept = 1;   // of the window, and of these with Android besides the one on display
    static constexpr double kApp = 16.6, kLead = 10.5;  // from a call to the first deadline on offer, and from each to its refresh
    static constexpr double kHanding = 2, kUnseen = 0.1;  // from a call until the GPU has the picture, and what no time stamp shows of a frame
    static constexpr double kApart = 12345;        // the GPU's clock from the app's

    // Per second, ms per second and share of the time. Then of the pictures: later than meant for them, and what moves has gone
    // farther or less far than the time from one to the next. In ms: the longest of these times, and from call to display.
    struct Seen { double pictures = 0, physics = 0, idle = 0, late = 0, wrong = 0, longest = 0, delay = 0; };
    Seen run(double seconds) const {
        struct Frame { double handed, begun, foreseen, drawn, stamped, done, draw, known, expected; std::vector<std::array<double, 3>> pieces; };
        std::vector<Pass> cycle(std::begin(kOnce), std::end(kOnce));
        for (int i = 0; i < kSteps; ++i) cycle.insert(cycle.end(), std::begin(kEachStep), std::end(kEachStep));
        std::vector<double> cost(cycle.size());  // nanoseconds per particle, as far as the app knows
        double whole = 0, before = 0;
        for (size_t i = 0; i < cycle.size(); ++i) cost[i] = cycle[i].ms * 1e6 / kParticles;

        Governor governor;
        Budget budget;
        Pacer pacer;
        GpuClock clock;
        Moments moments;
        std::mt19937 random(7);
        std::lognormal_distribution<double> differs(-rough * rough / 2, rough), wavers(-0.0008, 0.04);
        std::deque<Frame> under;  // way, oldest first
        std::vector<double> shown;  // when each picture came to the display
        size_t at = 0;
        uint32_t done = 0;
        long cycles = 0;
        double now = 0, due = 0, last = -1, free = 0, known = drawMs, seenAt = 0, through = 0, period = 1000.0 / 60;
        const double start = 3000, end = start + seconds * 1000, refresh = 1000 / hz;
        Seen seen;
        for (const Pass& p : cycle) whole += p.ms;
        const auto phase = [&] { return double(cycles) + (before + cycle[at % cycle.size()].ms * done / kParticles * (at < cycle.size())) / whole; };
        // When the GPU will be through with the frame before, as far as the app knows. 0 = it is.
        const auto through2 = [&] { return under.empty() || under.back().done <= now ? 0 : std::max(through, under.back().handed) + under.back().expected; };
        while (now < end) {
            const double called = now;
            if (under.size() == 2) {
                const Frame f = under.front();
                under.pop_front();
                now = std::max(now, f.done);
                std::vector<double> time(cycle.size()), count(cycle.size());
                for (const auto& [pass, ns, n] : f.pieces) {
                    time[size_t(pass)] += ns;
                    count[size_t(pass)] += n;
                }
                for (size_t i = 0; i < cycle.size(); ++i)
                    if (count[i] > 0) cost[i] += (time[i] / count[i] - cost[i]) * 0.25;
                known += (f.draw - known) * std::clamp((f.done - seenAt) / 110, 0.15, 0.5);
                seenAt = f.done;
                clock.learn((f.begun + kApart) * 1e-3, (f.stamped + kApart) * 1e-3, f.handed * 1e-3, now * 1e-3);
                through = clock.app((f.stamped + kApart) * 1e-3) * 1e3;
                moments.done(f.drawn * 1e-3, (f.drawn - f.foreseen) * 1e-3);
            }
            Frame f;
            std::array<Refresh, 7> offers;  // more are not
            for (size_t i = 0; i < offers.size(); ++i) {
                offers[i].at = (std::ceil((called + kApp + kLead) / refresh - 1e-6) + double(i)) * refresh * 1e-3;
                offers[i].deadline = offers[i].at - kLead * 1e-3;
            }
            Moments::Picture p;
            p.begun = called * 1e-3;
            if (!under.empty()) p.before = (std::max(through, under.back().handed) + under.back().known) * 1e-3;
            f.foreseen = std::max(through2(), now + kHanding) + known;
            p.ready = f.foreseen * 1e-3;
            p.period = period * 1e-3;
            p.images = kImages;
            p.hand = hand;
            const double meant = moments.next(offers, p) * 1e3, dt = moments.gap() > 0 ? moments.gap() : last < 0 ? 1.0 / 60 : (called - last) * 1e-3;
            last = called;
            Governor::Input in;
            in.dt = dt;
            in.drawMs = known;
            in.simulating = true;
            in.thermalStatus = status;
            in.behind = pacer.behind();
            in.refreshHz = float(hz);
            in.hand = hand;
            in.stir = stars ? 10 : 1000;
            in.stars = stars;
            const Governor::Plan plan = governor.update(in);
            period = 1000.0 / plan.targetFps;

            // The window gives back an image as soon as the display has taken another one, and the GPU may draw to it once that is shown.
            const size_t held = size_t(kImages - 1 - kKept);
            const double image = shown.size() >= held ? shown[shown.size() - held] : 0;
            now = std::max(now, image - kLead);
            const double fine = plan.renderScale / 0.68, slower = 1 / (1 - others);
            f.draw = drawMs * picture(now * 1e-3) * (stars ? 0.15 + 0.85 * fine * fine : 1) * wavers(random) * slower;
            f.known = known;
            f.handed = now + kHanding;
            f.begun = std::max({f.handed, free, image});
            f.drawn = f.begun + f.draw;
            const double soonest = std::max(std::ceil((f.drawn + kLead) / refresh - 1e-6) * refresh, shown.empty() ? 0 : shown.back() + refresh);
            if (now > start) {
                const double gap = std::max(meant, soonest) - shown.back();
                ++seen.pictures;
                seen.idle += f.begun - free;
                seen.late += soonest > meant + 1;
                seen.wrong += std::abs(gap - dt * 1e3) > 4;
                seen.longest = std::max(seen.longest, gap);
                seen.delay += std::max(meant, soonest) - called;
            }
            shown.push_back(std::max(meant, soonest));

            if (plan.full) budget.measured((through2() - f.handed) * 1e6);
            budget.begin(plan.solverMs * 1e6);
            free = f.drawn;
            const double from = phase();
            bool limited = false;
            pacer.begin(dt, 1000);  // as fast as it can
            while (true) {
                while (at < cycle.size()) {
                    const uint32_t left = kParticles - done, least = std::min(cycle[at].least ? cycle[at].least : left, left);
                    const uint32_t n = budget.left() ? budget.admit(left, least, cost[at]) : 0;
                    if ((limited = n == 0)) break;
                    double ns = 0;
                    for (uint32_t i = 0; i < n; i += least)
                        ns += cycle[at].ms * 1e6 * std::min(least, n - i) / kParticles * differs(random) * slower * physics(now * 1e-3);
                    budget.spend(cost[at] * n);
                    f.pieces.push_back({double(at), ns, double(n)});
                    free += ns * 1e-6;
                    if (now > start) seen.physics += ns * 1e-6 / slower;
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
            f.expected = budget.spent() * 1e-6 + known;
            f.stamped = free;
            f.done = free += kUnseen;
            under.push_back(f);
            // The next refresh of the display at which a picture is due.
            due = (called - due > period ? called + period : due + period) + moments.skip() * 1e3;
            now = std::max(std::ceil((due - 2) / refresh), std::floor(now / refresh) + 1) * refresh;
        }
        seen.idle /= seconds * 1000;
        for (double* v : {&seen.late, &seen.wrong, &seen.delay}) *v /= seen.pictures;
        seen.pictures /= seconds;
        seen.physics /= seconds;
        return seen;
    }
};

void print(const char* what, const Phone::Seen& s) {
    std::printf("    %s: %.0f pictures/s, physics %.0f ms/s, idle %.1f %%, late %.1f %%, wrong steps %.1f %%, longest gap %.0f ms, %.0f ms to the display\n", what,
                s.pictures, s.physics, s.idle * 100, s.late * 100, s.wrong * 100, s.longest, s.delay);
}

}  // namespace

TEST("budget/the GPU has no pauses while physics lags, and pictures still come in time") {
    for (double hz : {120.0, 60.0})
        for (double drawMs : {8.4, 14.0, 18.4, 26.0})
            for (double others : {0.0, 0.1}) {
                Phone phone;
                phone.hz = hz;
                phone.drawMs = drawMs;
                phone.others = others;
                const Phone::Seen s = phone.run(60);
                char what[96];
                std::snprintf(what, sizeof what, "%3.0f Hz, %4.1f ms a picture, others take %2.0f %%", hz, drawMs, others * 100);
                print(what, s);
                CHECK(s.idle < 0.03);
                CHECK(s.late < 0.03);
                CHECK(s.wrong < 0.03);
                CHECK(s.physics > 300);
            }
}

TEST("budget/pictures of stars come often enough to look like motion, whatever one costs") {
    for (double drawMs : {8.0, 25.0, 40.0, 61.0}) {  // the last one: a black hole beside a star with APK 263, 5 pictures per second then
        Phone phone;
        phone.drawMs = drawMs;
        phone.stars = true;
        const Phone::Seen s = phone.run(60);
        char what[96];
        std::snprintf(what, sizeof what, "%4.1f ms a picture", drawMs);
        print(what, s);
        CHECK(s.pictures > 14);  // a movement of less than a dot from one to the next
        CHECK(s.physics > 320);
        CHECK(s.idle < 0.03);
        CHECK(s.wrong < 0.03);
    }
}

TEST("budget/what moves goes by the refreshes of the display, whatever happens to the GPU") {
    constexpr auto kSame = [](double) { return 1.0; };
    constexpr auto kWavers = [](double t) { return 1 + 0.35 * std::sin(t * 0.9); };
    constexpr auto kSteps = [](double t) { return std::fmod(t, 8) < 4 ? 1.0 : 1.5; };
    constexpr auto kHiccups = [](double t) { return std::fmod(t, 3) < 0.05 ? 3.0 : 1.0; };
    const struct { const char* name; double ms; bool hand; double (*picture)(double); double (*physics)(double); } kinds[] = {
        {"pictures of 9 to 19 ms", 14, false, kWavers, kSame},
        {"pictures 1.5 times as slow every other 4 s", 14, false, kSteps, kSame},
        {"physics as well", 14, false, kSteps, kSteps},
        {"a hiccup every 3 s", 14, false, kHiccups, kHiccups},
        {"under a finger", 14, true, kSame, kSame},
        {"under a finger, with light pictures", 8, true, kSame, kSame}};
    for (double hz : {120.0, 60.0})
        for (const auto& k : kinds) {
            Phone phone;
            phone.hz = hz;
            phone.drawMs = k.ms;
            phone.hand = k.hand;
            phone.picture = k.picture;
            phone.physics = k.physics;
            const Phone::Seen s = phone.run(120);
            char what[96];
            std::snprintf(what, sizeof what, "%3.0f Hz, %s", hz, k.name);
            print(what, s);
            CHECK(s.wrong < 0.03);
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

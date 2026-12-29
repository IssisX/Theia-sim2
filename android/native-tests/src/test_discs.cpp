// The glowing discs of black holes, told from the recorded moments of a run.
#include <algorithm>

#include "check.h"
#include "core/snapshot.h"
#include "core/units.h"
#include "engine/discs.h"

using namespace theia;

namespace {

constexpr double kStep = 0.1;  // between recorded moments
constexpr double kSun = units::kSunMass;

gpu::Hole hole(double suns, float x, double eaten) {
    gpu::Hole h{};
    h.mass = float(suns * kSun);
    h.x = x;
    h.horizon = float(0.4246 * suns / 1e5);
    h.reach = 3 * h.horizon;
    h.swallowed = float(eaten * kSun);
    h.spinZ = float(-10 * eaten);
    return h;
}
gpu::SimState at(double time, std::initializer_list<gpu::Hole> holes) {
    gpu::SimState s{};
    s.timeHi = float(time);
    s.timeLo = float(time - double(s.timeHi));
    std::copy(holes.begin(), holes.end(), s.hole);
    return s;
}

struct Run {
    Recorder moments;
    Run() { moments.reset(1, {size_t(1) << 20}, kStep); }
    void add(const gpu::SimState& s) {
        static const std::vector<uint32_t> words(SNAPSHOT_WORDS);
        moments.append(double(s.timeHi) + s.timeLo, s, words.data());
    }
};

// A star of `suns` falls in from the first until the second time.
double eaten(double time, double suns, double from = 1.0, double to = 1.3) { return suns * std::clamp((time - from) / (to - from), 0.0, 1.0); }

}  // namespace

TEST("discs/the disc of a hole grows as it feeds, and glows on for hours") {
    for (const double suns : {1e5, 4.3e6}) {
        const auto state = [&](double t) { return at(t, {hole(suns, 0, eaten(t, 1))}); };
        Run run;
        for (int i = 0; i <= 600; ++i) run.add(state(i * kStep));
        Discs discs;
        CHECK_NEAR(discs.at(run.moments, nullptr, 0.95)[0].glow, 0, 0);
        double brighter = 0, wider = 0, most = 0;
        Disc before = discs.at(run.moments, nullptr, 1.0)[0];
        for (double t = 1.0; t < 6; t += 0.01) {
            const Disc d = discs.at(run.moments, nullptr, t)[0];
            brighter = std::max(brighter, double(d.glow - before.glow));
            if (before.end > 0) wider = std::max(wider, double(d.end - before.end));
            most = std::max(most, double(d.glow));
            before = d;
        }
        const Disc full = discs.at(run.moments, nullptr, 6)[0], late = discs.at(run.moments, nullptr, units::fromHours(8))[0];
        std::printf("    %.3g Suns: at most %.3f, %.4f brighter and %.3f wider from one picture to the next; after 8 h %.3f\n", suns, most, brighter, wider, late.glow);
        CHECK(most > 0.8);
        CHECK_NEAR(brighter, 0, 0.018);  // at 1x a hundredth of a unit is a ninetieth of a second
        CHECK_NEAR(wider, 0, 0.06);
        CHECK_NEAR(full.end, 14, 1e-4);
        CHECK_NEAR(full.axis.z, -1, 1e-6);
        CHECK(late.glow > 0.2 && late.glow < most - 0.1);
    }
}

TEST("discs/live they are as played back, in whatever order somebody looks") {
    const auto state = [](double t) { return at(t, {hole(1e5, 0, eaten(t, 1) + eaten(t, 0.2, 2, 9))}); };
    Run run;
    for (int i = 0; i <= 200; ++i) run.add(state(i * kStep));
    double apart = 0, wider = 0, jumps = 0;
    Discs live;
    Run sofar;
    size_t next = 0;
    for (double t = 0.5; t < 12; t += 0.037) {
        // The latest that the solver told is a little ahead of the picture, and the newest moments may not be here yet.
        while (double(next) * kStep <= t - 0.05) sofar.add(state(double(next++) * kStep));
        const gpu::SimState latest = state(t + 0.03);
        const Disc a = live.at(sofar.moments, &latest, t)[0], b = Discs().at(run.moments, nullptr, t)[0];
        apart = std::max(apart, double(std::abs(a.glow - b.glow)));
        if (std::min(a.glow, b.glow) > 0.02f) wider = std::max(wider, double(std::abs(a.end - b.end)));
    }
    Discs one;
    for (int i = 0; i < 300; ++i) {
        const double t = 0.05 * ((i * 97) % 300);
        const Disc a = one.at(run.moments, nullptr, t)[0], b = Discs().at(run.moments, nullptr, t)[0];
        jumps = std::max({jumps, double(std::abs(a.glow - b.glow)), double(std::abs(a.end - b.end))});
    }
    // Another way is taken from the middle on: nothing of the old one is left.
    run.moments.truncate(5);
    for (int i = 51; i <= 100; ++i) run.add(at(i * kStep, {hole(1e5, 0, 1 + eaten(5, 0.2, 2, 9))}));
    const Disc a = one.at(run.moments, nullptr, 9.95)[0], b = Discs().at(run.moments, nullptr, 9.95)[0];
    std::printf("    live and played back %.4f apart in light and %.2f horizons in size\n", apart, wider);
    CHECK_NEAR(apart, 0, 0.03);
    CHECK_NEAR(wider, 0, 0.7);
    CHECK_NEAR(jumps, 0, 0);
    CHECK_NEAR(a.glow, b.glow, 0);
}

TEST("discs/a long run that keeps fewer moments shows the same ones") {
    const auto state = [](double t) { return at(t, {hole(1e5, 0, eaten(t, 1))}); };
    Run fine, coarse;
    for (int i = 0; i <= 400; ++i) {
        fine.add(state(i * kStep));
        if (i % 4 == 0) coarse.add(state(i * kStep));
    }
    for (const double t : {2.0, 3.0, 5.0, 20.0, 39.0}) {
        const Disc a = Discs().at(fine.moments, nullptr, t)[0], b = Discs().at(coarse.moments, nullptr, t)[0];
        CHECK_NEAR(a.glow, b.glow, 0.02);
        CHECK_NEAR(a.end, b.end, 1.5);
    }
}

TEST("discs/two holes share the space between them, and one that takes in the other keeps glowing") {
    constexpr double kMeet = 10.0, kGiant = 4.3e6;
    const float h = hole(kGiant, 0, 0).horizon;
    const auto state = [&](double t) {
        const float away = std::max(float(400 - 27 * t), 0.0f);
        if (t < kMeet) return at(t, {hole(kGiant, 0, eaten(t, 5)), hole(kGiant, away, eaten(t, 2, 3, 3.4))});
        gpu::Hole one = hole(2 * kGiant, 0, 7);
        one.spinX = 1e6f;  // of their way around each other
        return at(t, {one, gpu::Hole{}});
    };
    Run run;
    for (int i = 0; i <= 300; ++i) run.add(state(i * kStep));
    Discs discs;
    double over = -1e9, brightest = 0, wider = 0, before = 0;
    for (double t = 0; t < kMeet - 0.11; t += 0.05) {
        const auto d = discs.at(run.moments, nullptr, t);
        const double away = 400 - 27 * t;
        over = std::max(over, (d[0].end + d[1].end) * h - 1.06 * away);  // their last shreds may touch
        brightest = std::max(d[0].glow, d[1].glow);
    }
    const Disc first = discs.at(run.moments, nullptr, kMeet + 0.01)[0];
    for (double t = kMeet + 0.01; t < 20; t += 0.01) {
        const Disc d = discs.at(run.moments, nullptr, t)[0];
        if (before > 0) wider = std::max(wider, d.end - before);
        before = d.end;
    }
    std::printf("    glow %.3f, then %.3f, from %.1f to %.1f horizons\n", brightest, first.glow, first.end, before);
    CHECK(over < 0);
    CHECK(brightest > 0.5);
    CHECK_NEAR(first.glow, brightest, 0.05);
    CHECK(first.end < 5);
    CHECK_NEAR(wider, 0, 0.06);
    CHECK_NEAR(before, 14, 1e-4);
    CHECK_NEAR(first.axis.x, 1, 1e-3);
    CHECK_NEAR(discs.at(run.moments, nullptr, 15)[1].glow, 0, 0);
}

TEST("discs/a planet beside stars has none, and the hole that swallows it glows a little") {
    const auto state = [](double t) {
        gpu::Hole planet = hole(2.4e-5, 60, 0);  // eight Earths
        planet.horizon = 0;
        return t < 2 ? at(t, {hole(1e5, 0, 0), planet}) : at(t, {hole(1e5 + 2.4e-5, 0, 0), gpu::Hole{}});
    };
    Run run;
    for (int i = 0; i <= 60; ++i) run.add(state(i * kStep));
    Discs discs;
    const auto before = discs.at(run.moments, nullptr, 1.5), after = discs.at(run.moments, nullptr, 3);
    CHECK_NEAR(before[0].glow, 0, 0);
    CHECK_NEAR(before[1].glow, 0, 0);
    CHECK_NEAR(after[1].glow, 0, 0);
    CHECK(after[0].glow < 0.2);
}

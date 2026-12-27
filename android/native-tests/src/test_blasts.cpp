// Which rise of the power in shock fronts counts as a new blast.
#include <cmath>

#include "check.h"
#include "core/blasts.h"

using namespace theia;

namespace {

constexpr double kScale = 0.004, kStep = 0.011;

// The power in the fronts of an impact as the solver has shown it: up at once, down by a third of it every 0.4.
double hit(double t, double at, double peak) {
    if (t < at) return 0;
    return peak * std::min((t - at) / 0.05, 1.0) * std::exp(-(t - at) / 0.35);
}

}  // namespace

TEST("blasts/an impact and a second one are found where they begin, and nothing else") {
    std::vector<Blast> blasts;
    BlastWatch watch;
    watch.reset();
    for (int i = 1; i < 2000; ++i) {
        const double t = i * kStep;
        const double tremble = 4e-6 * (1 + std::sin(t * 40));
        const Vec3f where{float(t), 0, 0};
        watch.feed(t, hit(t, 3.0, 0.0038) + hit(t, 5.3, 0.0006) + hit(t, 12.0, 0.002) + tremble, where, kScale, blasts);
    }
    CHECK(blasts.size() == 3);
    if (blasts.size() != 3) return;
    const double begin[] = {3.0, 5.3, 12.0}, peak[] = {0.0038, 0.0006, 0.002};
    for (int i = 0; i < 3; ++i) {
        CHECK_NEAR(blasts[size_t(i)].time, begin[i], 0.03);
        CHECK_NEAR(blasts[size_t(i)].power, peak[i], 0.25 * peak[i]);
        CHECK_NEAR(blasts[size_t(i)].center.x, begin[i], 0.05);
    }
}

TEST("blasts/going back to any moment and on from there is the same as never having gone further") {
    auto same = [](const Blast& a, const Blast& b) {
        return a.time == b.time && a.power == b.power && a.peak == b.peak && a.center.x == b.center.x;
    };
    uint32_t seed = 7;
    auto random = [&] { return (seed = seed * 1664525u + 1013904223u) / 4294967296.0; };
    size_t most = 0, rising = 0;
    for (int round = 0; round < 200; ++round) {
        // Hits with ups and downs of their own, in two courses that part at some moment.
        std::vector<double> power[2];
        double level = 0;
        const size_t part = 5 + size_t(random() * 50);
        for (size_t i = 0; i < 60; ++i)
            for (int k = 0; k < 2; ++k) {
                if (i < part && k == 1) {
                    power[1].push_back(power[0].back());
                    continue;
                }
                level = random() < 0.12 ? random() * 0.004 : level * (0.6 + 0.6 * random());
                power[k].push_back(level);
            }
        std::vector<Blast> blasts, others;
        BlastWatch watch, other;
        std::vector<BlastWatch::Mark> marks;
        auto feed = [&](BlastWatch& w, std::vector<Blast>& b, int k, size_t from) {
            for (size_t i = from; i < 60; ++i) {
                w.feed(double(i + 1) * kStep, power[k][i], {float(i), 0, 0}, kScale, b);
                if (k == 0) marks.push_back(w.mark(b));
            }
        };
        feed(watch, blasts, 0, 0);
        feed(other, others, 1, 0);
        rising += marks[part - 1].rising;
        watch.goBack(marks[part - 1], blasts);
        CHECK(watch.time() == double(part) * kStep && blasts.size() == marks[part - 1].count);
        feed(watch, blasts, 1, part);
        CHECK(blasts.size() == others.size());
        for (size_t i = 0; i < blasts.size() && i < others.size(); ++i) CHECK(same(blasts[i], others[i]));
        most = std::max(most, blasts.size());
    }
    std::printf("    up to %zu blasts in a course, %zu of 200 parted in the middle of one\n", most, rising);
    CHECK(most > 3 && rising > 20 && rising < 180);
}

TEST("blasts/old recordings without marks go on as well as their power tells") {
    for (const double known : {hit(3.2, 3.0, 0.0038), 1e30}) {
        std::vector<Blast> blasts = {{3.0, 0.0038, {}, 3.05}, {4.5, 0.001, {}, 4.55}};
        BlastWatch watch;
        watch.goBack(BlastWatch::guess(3.2, known, blasts), blasts);
        CHECK(blasts.size() == 1 && blasts[0].power == 0.0038);
        for (double t = 3.2 + kStep; t < 5; t += kStep) watch.feed(t, hit(t, 3.0, 0.0038), {}, kScale, blasts);
        CHECK(blasts.size() == 1 && blasts[0].power == 0.0038);  // not found again
        for (double t = watch.time() + kStep; t < 8; t += kStep) watch.feed(t, hit(t, 6.0, 0.002), {}, kScale, blasts);
        CHECK(blasts.size() == 2);  // but what comes later is
        // On its way up it can still get stronger, and before it began there was none.
        watch.goBack(BlastWatch::guess(3.02, 0.0009, blasts), blasts);
        CHECK(blasts.size() == 1 && blasts[0].power == 0.0009);
        watch.feed(3.04, 0.0025, {}, kScale, blasts);
        CHECK(blasts.size() == 1 && blasts[0].power == 0.0025);
        watch.goBack(BlastWatch::guess(2.9, 0, blasts), blasts);
        CHECK(blasts.empty());
    }
}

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

TEST("blasts/a run that goes on from a moment in between does not find the blast before it again") {
    for (const double known : {hit(3.2, 3.0, 0.0038), 1e30}) {  // old recordings do not tell the power
        std::vector<Blast> blasts = {{3.0, 0.0038, {}, 3.05}};
        BlastWatch watch;
        watch.goBack(3.2, known, blasts);
        CHECK(blasts.size() == 1 && blasts[0].power == 0.0038);
        for (double t = 3.2 + kStep; t < 5; t += kStep) watch.feed(t, hit(t, 3.0, 0.0038), {}, kScale, blasts);
        CHECK(blasts.size() == 1 && blasts[0].power == 0.0038);
        for (double t = watch.time() + kStep; t < 8; t += kStep) watch.feed(t, hit(t, 6.0, 0.002), {}, kScale, blasts);
        CHECK(blasts.size() == 2);  // but what comes later, it does
    }
}

TEST("blasts/going back into a rise takes back how far it went, and it goes on as the same blast") {
    const double rise[] = {0, 0.0001, 0.0038, 0.0020, 0.0008, 0.0003};  // a moment is recorded at the second
    auto run = [&](BlastWatch& watch, std::vector<Blast>& blasts, int from, double share) {
        for (int i = from; i < 6; ++i) watch.feed(3.0 + i * kStep, rise[i] * share, {float(i), 0, 0}, kScale, blasts);
    };
    std::vector<Blast> blasts;
    BlastWatch watch;
    watch.reset();
    run(watch, blasts, 0, 1);
    CHECK(blasts.size() == 1 && blasts[0].power == 0.0038);
    CHECK_NEAR(blasts[0].time, 3.0, 1e-9);
    CHECK_NEAR(blasts[0].peak, 3.0 + 2 * kStep, 1e-9);
    // In the new course it gets half as strong.
    watch.goBack(3.0 + kStep, rise[1], blasts);
    CHECK(blasts.size() == 1 && blasts[0].power == rise[1] && blasts[0].peak == 3.0 + kStep);
    run(watch, blasts, 2, 0.5);
    CHECK(blasts.size() == 1);
    CHECK_NEAR(blasts[0].power, 0.0019, 1e-9);
    CHECK_NEAR(blasts[0].peak, 3.0 + 2 * kStep, 1e-9);
    CHECK(blasts[0].center.x == 1);
    // Before it began there was none.
    watch.goBack(2.9, 0, blasts);
    CHECK(blasts.empty());
    run(watch, blasts, 0, 1);
    CHECK(blasts.size() == 1 && blasts[0].power == 0.0038);
}

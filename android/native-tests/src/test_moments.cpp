// Which refresh of the display each picture is meant for, and what the GPU's clock says in the app's time.
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <random>
#include <vector>

#include "check.h"
#include "engine/gpu_clock.h"
#include "engine/moments.h"

using namespace theia;

namespace {

// A display and the pictures on their way to it. In seconds.
struct Show {
    double hz = 120;
    int images = 5;
    bool hand = false;
    static constexpr double kApp = 0.0166, kLead = 0.0105;  // from a begin to the first deadline on offer, and from each to its refresh

    Moments moments;
    struct Way { double ready, late; };
    std::deque<Way> under;
    std::vector<double> begun, shown, gap;  // of each picture: its begin, its refresh, and how far what it shows has gone on since the one before

    // One more picture: foreseen to be ready `takes` after its begin, and ready `late` after that.
    void picture(double now, double period, double takes, double late = 0) {
        if (under.size() == 2) {  // the app looks at a frame when the one after it is done as well
            moments.done(under.front().ready, under.front().late);
            under.pop_front();
        }
        std::array<Refresh, 7> offers;  // more are not
        for (size_t i = 0; i < offers.size(); ++i) {
            offers[i].at = refresh(now + kApp) + double(i) / hz;
            offers[i].deadline = offers[i].at - kLead;
        }
        Moments::Picture p;
        p.begun = now;
        p.before = under.empty() ? 0 : under.back().ready;
        p.ready = now + takes;
        p.period = period;
        p.images = images;
        p.hand = hand;
        const double meant = moments.next(offers, p), ready = now + takes + late;
        under.push_back({ready, late});
        begun.push_back(now);
        gap.push_back(moments.gap());
        shown.push_back(std::max({meant, refresh(ready), shown.empty() ? 0 : shown.back() + 1 / hz}));
    }
    // Pictures at an even beat from there on, for that long. Returns when the next one is due.
    double run(double from, double seconds, double fps, double takes, double late = 0) {
        for (double end = from + seconds - 1e-6; from < end; from += 1 / fps + moments.skip()) picture(from, 1 / fps, takes, late);
        return from;
    }
    double delay(size_t i) const { return shown[i] - begun[i]; }
    // How far off the time is that what the pictures show believes in, in all from that picture on, and the most from one to the next.
    double off(size_t from = 1) const {
        double most = 0;
        for (size_t i = from; i < gap.size(); ++i) most = std::max(most, std::abs(shown[i] - shown[i - 1] - gap[i]));
        return most;
    }
    double longest(size_t from = 1) const {
        double most = 0;
        for (size_t i = from; i < shown.size(); ++i) most = std::max(most, shown[i] - shown[i - 1]);
        return most;
    }

private:
    double refresh(double ready) const { return std::ceil((ready + kLead) * hz - 1e-6) / hz; }
};

}  // namespace

TEST("moments/pictures of any length appear at an even beat, also those that take longer than Android looks ahead") {
    for (double hz : {60.0, 120.0})
        for (double fps : {60.0, 30.0, 20.0, 10.0, 6.0})
            for (double part : {0.3, 0.9}) {
                Show s;
                s.hz = hz;
                s.run(1, 5, fps, part / fps);
                CHECK(s.off() < 1e-6);
                CHECK_NEAR(s.longest(10), 1 / fps, 1e-6);
                for (size_t i = 10; i < s.shown.size(); ++i) CHECK(s.delay(i) < std::max(part / fps, Show::kApp) + Show::kLead + 2 / hz);
            }
}

TEST("moments/a new rate or slower pictures make one gap longer or shorter, and nothing jumps") {
    for (double hz : {60.0, 120.0}) {
        Show s;
        s.hz = hz;
        double t = s.run(1, 2, 60, 0.012);
        for (double takes : {0.020, 0.012, 0.028, 0.012}) {
            t = s.run(t, 4, 30, takes);
            t = s.run(t, 4, 60, 0.012);
        }
        CHECK(s.off() < 1e-6);
        CHECK(s.longest() < 1.0 / 30 + 1.01 / hz);
        // In the end pictures come as soon as at the beginning.
        CHECK_NEAR(s.delay(s.shown.size() - 1), s.delay(60), 1e-6);
    }
}

TEST("moments/on a display without a refresh to spare one late picture delays all after it, until one is left out") {
    Show s;
    s.hz = 60;
    double t = s.run(1, 1, 60, 0.012);
    const size_t before = s.shown.size() - 1;
    s.picture(t, 1.0 / 60, 0.012, 0.020);  // 20 ms more than foreseen
    t = s.run(t + 1.0 / 60, 2, 60, 0.012);
    const size_t after = s.shown.size();
    CHECK(s.delay(after - 1) > s.delay(before) + 0.9 / 60);  // nobody could show two at once
    CHECK(s.off(before + 5) < 1e-6);                          // and what they show knows of it
    s.run(t, 8, 60, 0.012);
    CHECK_NEAR(s.delay(s.shown.size() - 1), s.delay(before), 1e-6);
    CHECK(s.off(before + 5) < 1e-6);
    CHECK_NEAR(s.longest(after), 1.0 / 60, 1e-6);  // the one left out is not missed
}

TEST("moments/a finger waits no longer than it has to") {
    for (double hz : {120.0, 60.0})
        for (bool hand : {false, true}) {
            Show s;
            s.hz = hz;
            const double t = s.run(1, 2, 60, 0.040);
            const size_t slow = s.shown.size();
            s.hand = hand;
            s.run(t, 1, 60, 0.008);
            const double first = s.delay(slow - 1), last = s.delay(s.shown.size() - 1);
            std::printf("    %3.0f Hz, %s: %.0f ms from begin to display, one second later %.0f\n", hz, hand ? "with a finger" : "without one", first * 1e3, last * 1e3);
            // Without one the pictures would only take turns in being shown for longer and shorter, and nobody would have asked for it.
            CHECK(hand ? last < first - 1.5 / hz : last > first - 1.1 / hz);
            CHECK(s.off() < 1e-6);
        }
}

TEST("moments/a long way to the display that is no longer needed is given up in one step") {
    for (double hz : {60.0, 120.0})
        for (bool hand : {false, true}) {
            Show s;
            s.hz = hz;
            const double t = s.run(1, 2, 10, 0.200);  // a first look at something large
            const size_t slow = s.shown.size();
            s.hand = hand;
            s.run(t, hand ? 0.5 : 3.5, 30, 0.012);
            CHECK(s.delay(slow - 1) > 0.210);
            CHECK(s.delay(s.shown.size() - 1) < std::max(0.012, Show::kApp) + Show::kLead + 2 / hz);
            int others = 0;
            for (size_t i = slow + 1; i < s.shown.size(); ++i) others += std::abs(s.shown[i] - s.shown[i - 1] - 1.0 / 30) > 1e-6;
            CHECK(others <= (hand ? 6 : 2));
            CHECK(s.off() < 1e-6);
        }
}

TEST("moments/no more pictures wait than the window has images for") {
    for (int images : {4, 5}) {
        Show s;
        s.images = images;
        double t = s.run(1, 1, 60, 0.012);
        for (int i = 0; i < 6; ++i, t += 1.0 / 60) s.picture(t, 1.0 / 60, 0.012, 0.050);
        const double most = (images - 2) / 60.0 + 0.0051;
        t = s.run(t, 0.5, 60, 0.012);
        const size_t from = s.shown.size();
        s.run(t, 1, 60, 0.012);
        for (size_t i = from; i < s.shown.size(); ++i) CHECK(s.delay(i) < most);
    }
}

TEST("moments/pictures that are often late are expected later, and sooner again once they are not") {
    Show s;
    std::mt19937 random(3);
    std::uniform_real_distribution<double> late(0, 0.006);
    double t = 1;
    size_t from = 0;
    const auto wrong = [&](double seconds, double most) {
        from = s.shown.size();
        for (int i = 0; i < int(seconds * 40); ++i, t += 0.025 + s.moments.skip()) s.picture(t, 0.025, 0.015, late(random) * most);
        int n = 0;
        for (size_t i = from + 1; i < s.shown.size(); ++i) n += std::abs(s.shown[i] - s.shown[i - 1] - s.gap[i]) > 0.004;
        return double(n) / double(s.shown.size() - from);
    };
    wrong(3, 1);
    const double rough = wrong(20, 1), spare = s.moments.margin();
    std::printf("    up to 6 ms late: %.1f %% wrong steps, %.1f ms to spare\n", 100 * rough, 1e3 * spare);
    CHECK(rough < 0.02);
    CHECK(spare > 0.003 && spare < 0.0061);
    CHECK(wrong(40, 0) < 0.001);
    CHECK(s.moments.margin() < 0.002);
}

TEST("moments/after a pause, or where Android names no refresh, nothing is known of the picture before") {
    Show s;
    s.run(1, 1, 60, 0.012);
    s.moments.reset();
    s.under.clear();
    s.picture(9, 1.0 / 60, 0.012);
    CHECK(s.moments.gap() == 0);
    s.picture(9 + 1.0 / 60, 1.0 / 60, 0.012);
    CHECK_NEAR(s.moments.gap(), 1.0 / 60, 1e-6);
    Moments::Picture p;
    p.begun = 10;
    CHECK(s.moments.next({}, p) == 0 && s.moments.gap() == 0 && s.moments.skip() == 0);
    s.moments.done(10.1, 0.1);  // of a picture that it never heard of
}

TEST("moments/the GPU's clock is known to a fraction of a millisecond, also after a nap of the phone") {
    std::mt19937 random(5);
    std::uniform_real_distribution<double> wait(0.0002, 0.004), work(0.005, 0.025), look(0.00005, 0.006);
    GpuClock clock;
    double now = 100, apart = 4321.5;
    const auto off = [&](int frames) {
        double most = 0;
        for (int i = 0; i < frames; ++i) {
            const double handed = now, begun = handed + wait(random), ended = begun + work(random), seen = ended + look(random);
            clock.learn(begun + apart, ended + apart, handed, seen);
            most = std::max(most, std::abs(clock.app(ended + apart) - ended));
            now = seen;
        }
        return most;
    };
    CHECK(off(1) < 0.0041);
    off(100);
    CHECK(off(1000) < 0.0005);
    apart += 3600;  // the app's clock stood still, the GPU's went on
    CHECK(off(1) < 0.0061);
    off(100);
    CHECK(off(1000) < 0.0005);
    apart = -now;  // or that one began anew
    off(100);
    CHECK(off(1000) < 0.0005);
}

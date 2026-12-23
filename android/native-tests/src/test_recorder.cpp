// Flight recorder: thinning, lookup and branching.
#include "check.h"
#include "core/recorder.h"

using namespace theia;

namespace {

constexpr uint32_t kParticles = 100;
constexpr size_t kBlock = kParticles * SNAPSHOT_WORDS * 4;

bool append(Recorder& r, double time) {
    std::vector<uint32_t> words(kParticles * SNAPSHOT_WORDS, uint32_t(time * 10));
    return r.append(time, gpu::SimState{}, words.data());
}

}  // namespace

TEST("recorder/thinning keeps first, last and pinned within the budget") {
    Recorder r;
    r.reset(kParticles, 32 * kBlock, 0.1);
    for (int i = 0; i < 32; ++i) CHECK(!append(r, i));
    r.pinNearest(5.1);
    r.pinNearest(16.8);
    CHECK(r[5].pinned && r[17].pinned);
    CHECK(append(r, 32));
    CHECK_NEAR(r.interval(), 0.2, 1e-12);
    CHECK(r.size() <= 32);
    CHECK(r.startTime() == 0 && r.endTime() == 32);
    int pinned = 0, before = 0;
    for (size_t i = 0; i < r.size(); ++i) {
        pinned += r[i].pinned && (r[i].time == 5 || r[i].time == 17);
        before += r[i].time == 31;
        CHECK(r[i].words[0] == uint32_t(r[i].time * 10));
        if (i) CHECK(r[i].time > r[i - 1].time && r[i].serial > r[i - 1].serial);
    }
    CHECK(pinned == 2);
    CHECK(before == 1);  // the latest sample at the moment of thinning
    // Long recordings stay in budget.
    for (int i = 33; i < 2000; ++i) {
        append(r, i);
        CHECK(r.bytes() <= 32 * kBlock);
    }
    CHECK(r.startTime() == 0 && r.endTime() == 1999);
    pinned = 0;
    for (size_t i = 0; i < r.size(); ++i) pinned += r[i].pinned;
    CHECK(pinned == 2);
}

TEST("recorder/bracket, indexAt, find and truncate") {
    Recorder r;
    r.reset(kParticles, 64 * kBlock, 1.0);
    CHECK(r.empty() && r.indexAt(3) == 0 && r.bracket(3).fraction == 0);
    r.pinNearest(1);
    r.truncate(1);
    for (int i = 1; i <= 10; ++i) append(r, i);
    CHECK(r.indexAt(-5) == 0 && r.indexAt(1) == 0 && r.indexAt(1.999) == 0 && r.indexAt(2) == 1);
    CHECK(r.indexAt(10) == 9 && r.indexAt(1e9) == 9);
    Recorder::Bracket b = r.bracket(3.25);
    CHECK(b.a == 2 && b.b == 3);
    CHECK_NEAR(b.fraction, 0.25, 1e-12);
    CHECK_NEAR(b.duration, 1.0, 1e-12);
    b = r.bracket(0);
    CHECK(b.a == 0 && b.b == 1 && b.fraction == 0);
    b = r.bracket(99);
    CHECK(b.a == 9 && b.b == 9 && b.fraction == 0);

    const uint64_t serial4 = r[3].serial, serial9 = r[8].serial;
    CHECK(r.find(serial4) && r.find(serial4)->time == 4);
    CHECK(!r.find(0) && !r.find(12345));
    r.truncate(6.5);
    CHECK(r.size() == 6 && r.endTime() == 6);
    CHECK(!r.find(serial9) && r.find(serial4));
    append(r, 7);
    CHECK(r.back().serial > serial9);  // serials are never reused after a branch
    r.truncate(-1);
    CHECK(r.empty() && r.bytes() == 0);
}

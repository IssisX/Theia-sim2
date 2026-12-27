// Flight recorder: thinning, lookup and branching.
#include <sys/resource.h>

#include <csignal>
#include <filesystem>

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
    r.reset(kParticles, {32 * kBlock}, 0.1);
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

TEST("recorder/the moments of a hit stay as close as they were, but never take all the room") {
    Recorder r;
    r.reset(kParticles, {96 * kBlock}, 1);
    for (int i = 0; i < 1000; ++i) {
        append(r, i);
        if (i >= 20 && i < 30) r.pinSince(18);
    }
    CHECK(r.bytes() <= 96 * kBlock);
    for (double t = 18; t < 30; ++t) CHECK(r[r.indexAt(t)].time == t);
    r.reset(kParticles, {96 * kBlock}, 1);
    for (int i = 0; i < 1000; ++i) {
        append(r, i);
        r.pinSince(0);
        CHECK(r.bytes() <= 96 * kBlock);
    }
    size_t pinned = 0;
    for (size_t i = 0; i < r.size(); ++i) pinned += r[i].pinned;
    CHECK(pinned == 32 && r.endTime() == 999);
    for (size_t i = 1; i < r.size(); ++i) CHECK(r[i].time - r[i - 1].time <= 2 * r.interval());
}

TEST("recorder/bracket, indexAt, find and truncate") {
    Recorder r;
    r.reset(kParticles, {64 * kBlock}, 1.0);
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

TEST("recorder/kept in a file it holds more, gives everything back and leaves nothing behind") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "theia-recorder-test";
    fs::remove_all(folder);
    fs::create_directory(folder);
    {
        Recorder r;
        r.reset(kParticles, {16 * kBlock, folder.string(), 200 * kBlock}, 0.1);
        CHECK(r.onDisk());
        CHECK(fs::is_empty(folder));  // nameless from the start, so not even a crash leaves it behind
        for (int i = 0; i < 1000; ++i) append(r, i);
        CHECK(r.size() > 90 && r.size() <= 200);
        for (size_t i = 0; i < r.size(); ++i) r.rest(r[i]);
        size_t wrong = 0;
        for (size_t i = 0; i < r.size(); ++i) {
            r.prefetch(i);
            for (uint32_t k = 0; k < kParticles * SNAPSHOT_WORDS; ++k) wrong += r[i].words[k] != uint32_t(r[i].time * 10);
        }
        CHECK(wrong == 0);

        // A block that is still being read stays as it is, whatever happens to the recording.
        const std::shared_ptr<uint32_t[]> held = r[0].words;
        r.reset(kParticles, {16 * kBlock, folder.string(), 200 * kBlock}, 0.1);
        for (int i = 5; i < 50; ++i) append(r, i);
        CHECK(held[0] == 0 && r[0].words[0] == 50);
    }
    {
        Recorder r;
        r.reset(kParticles, {16 * kBlock, (folder / "missing").string(), 200 * kBlock}, 0.1);
        CHECK(!r.onDisk());
        append(r, 1);
        r.rest(r[0]);  // must not touch what only exists in RAM
        CHECK(r[0].words[0] == 10);
    }
    fs::remove_all(folder);
}

TEST("recorder/goes on when the storage is full") {
    // The kernel refuses to let files grow past this, as it does on a full disk.
    rlimit old{};
    getrlimit(RLIMIT_FSIZE, &old);
    const auto handler = std::signal(SIGXFSZ, SIG_IGN);
    rlimit tight = old;
    tight.rlim_cur = size_t(80) << 20;
    setrlimit(RLIMIT_FSIZE, &tight);
    constexpr uint32_t kMany = 65536;  // 1.5 MB each
    Recorder r;
    r.reset(kMany, {0, std::filesystem::temp_directory_path().string(), size_t(1) << 30}, 0.1);
    CHECK(r.onDisk());
    std::vector<uint32_t> words(size_t(kMany) * SNAPSHOT_WORDS);
    for (uint32_t i = 0; i < 300; ++i) {
        std::fill(words.begin(), words.end(), i);
        r.append(i, gpu::SimState{}, words.data());
    }
    setrlimit(RLIMIT_FSIZE, &old);
    std::signal(SIGXFSZ, handler);
    size_t spilled = 0;
    for (size_t i = 0; i < r.size(); ++i) {
        CHECK(r[i].words[0] == uint32_t(r[i].time) && r[i].words[words.size() - 1] == uint32_t(r[i].time));
        spilled += r[i].spilled;
    }
    std::printf("    %zu of 300 kept, %zu of them in RAM\n", r.size(), spilled);
    CHECK(r.startTime() == 0 && r.endTime() == 299);
    CHECK(r.size() >= 16 && r.size() <= 64);
}

// Pictures of scenes with stars and black holes, see gpu/space.h.
#include <unistd.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <functional>
#include <random>
#include <utility>

#include "check.h"
#include "core/palette.h"
#include "core/run_file.h"
#include "core/scenario.h"
#include "core/snapshot.h"
#include "core/units.h"
#include "engine/engine.h"
#include "gpu.h"
#include "gpu/space.h"
#include "shared/gas.h"

using namespace theia;

namespace {

constexpr uint32_t kWide = 640, kHigh = 480, kTile = 80;
constexpr uint32_t kLensSpv[] = {
#include "test_lens.comp.inc"
};

class View {
public:
    Engine engine;
    double now = 1;

    // `scale`: how large the picture is worked out, or 0 for as large as time allows. `soft`: the same of its gas, 0 = as large.
    View(uint32_t particles, std::vector<PlacedBody> bodies, float scale = 0, float soft = 0) : engine(options(scale, soft)) {
        ok = engine.init({}, false);
        if (!ok) std::printf("    %s\n", engine.error().c_str());
        CHECK(ok);
        if (!ok) return;
        engine.attachOffscreen(kWide, kHigh, 1.0f);
        ImpactParams p;
        p.particleCount = particles;
        p.bodies = std::move(bodies);
        engine.post([=](Engine& e) {
            e.setOverlays(0);
            e.setParams(p);
        });
    }
    bool ok = false;
    static Engine::Options options(float scale, float soft) {
        Engine::Options o;
        o.renderScale = scale;
        o.glowScale = soft;
        o.validation = true;
        o.settleCycles = 2;
        o.solverMs = 1e6;
        return o;
    }
    void frames(int n) {
        for (int i = 0; i < n; ++i) engine.frame(now += 0.05);
    }
    std::vector<uint8_t> rested() {  // the camera and the sharp picture have come. A star that waits for its start boils on.
        for (int i = 0; i < 160 && engine.frame(now += 0.05); ++i) {}
        return engine.readPixels();
    }
};

int brightness(const std::vector<uint8_t>& px, uint32_t x, uint32_t y) {
    const uint8_t* p = &px[4 * (size_t(y) * kWide + x)];
    return p[0] + p[1] + p[2];
}

// The middle of a star's disc, in dots: that is where it is red. The sky and the glow around it are not. `within`: so many dots
// from where it should be.
struct Spot { double x, y; };
Spot discAt(const std::vector<uint8_t>& px, double x, double y, double within) {
    double sum = 0, across = 0, down = 0;
    for (uint32_t row = 0; row < kHigh; ++row)
        for (uint32_t column = 0; column < kWide; ++column)
            if (std::hypot(column + 0.5 - x, row + 0.5 - y) < within && px[4 * (size_t(row) * kWide + column)] > 150)
                ++sum, across += column + 0.5, down += row + 0.5;
    return {across / sum, down / sum};
}

double apart(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {  // of 255 on average
    double sum = 0;
    for (size_t i = 0; i < a.size(); ++i) sum += i % 4 == 3 ? 0 : std::abs(int(a[i]) - int(b[i]));
    return sum / (double(a.size()) / 4 * 3);
}

struct Gap {
    double mean = 0, square = 0, dots = 0;  // of 255 on average, by which one square of 16 dots is lighter or darker at most, share of dots off by more than 16
};
Gap between(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    constexpr uint32_t kSide = 16;
    Gap gap{apart(a, b)};
    for (uint32_t y = 0; y < kHigh; y += kSide)
        for (uint32_t x = 0; x < kWide; x += kSide)
            for (uint32_t c = 0; c < 3; ++c) {
                double sum = 0;
                for (uint32_t k = 0; k < kSide * kSide; ++k) {
                    const size_t at = 4 * (size_t(y + k / kSide) * kWide + x + k % kSide) + c;
                    const int d = int(a[at]) - int(b[at]);
                    sum += d;
                    gap.dots += (std::abs(d) > 16) / (3.0 * kWide * kHigh);
                }
                gap.square = std::max(gap.square, std::abs(sum) / (kSide * kSide));
            }
    return gap;
}

// The light of the points in the upper fifth, where there is only sky: all above the darker quarter of the dots around them.
double points(const std::vector<uint8_t>& px) {
    constexpr uint32_t kSide = 16, kRows = kHigh / 5 / kSide;
    double sum = 0;
    std::vector<int> around(kSide * kSide);
    for (uint32_t tile = 0; tile < kRows * (kWide / kSide); ++tile) {
        const uint32_t left = tile % (kWide / kSide) * kSide, top = tile / (kWide / kSide) * kSide;
        for (uint32_t k = 0; k < kSide * kSide; ++k) around[k] = brightness(px, left + k % kSide, top + k / kSide);
        const auto haze = around.begin() + kSide * kSide / 4;
        std::nth_element(around.begin(), haze, around.end());
        for (const int b : around) sum += std::max(b - *haze, 0);
    }
    return sum / (3.0 * kSide * kRows * kWide);
}

}  // namespace

TEST("space/places count in radii of a star, and in radii of Earth where there are planets alone") {
    for (BodyType type : {BodyType::Star, BodyType::Planet}) {
        ImpactParams p;
        p.particleCount = 4000;
        p.bodies = {{type, 1.0f, 0.3f, {-3.0f, 0, 0}, {}}, {type, 0.2f, 0.3f, {3.0f, 0, 0}, {}}};
        ScenarioBuilder builder;
        const Staging& s = builder.stage(p);
        const std::vector<uint32_t> homes = builder.homes();
        const std::vector<const BodyState*> bodies = s.solid();
        CHECK(bodies.size() == 2 && homes.size() == 2 * size_t(bodies[0]->particles + bodies[1]->particles));
        size_t i = 0;
        for (const BodyState* b : bodies) {
            double most = 0;
            const auto part = [](uint32_t w) { return double(int16_t(w & 0xFFFFu)) / 32767.0 * HOME_REACH; };
            for (uint32_t k = 0; k < b->particles; ++k, i += 2) most = std::max(most, std::hypot(part(homes[i]), part(homes[i] >> 16), part(homes[i + 1])));
            const double edge = type == BodyType::Star ? 1.0 : b->radius;
            std::printf("    %s of %.2f: radius %.3f, the outermost place %.3f\n", type == BodyType::Star ? "star" : "planet", b->mass, b->radius, most);
            CHECK(most > 0.5 * edge && most < 1.1 * edge);  // few particles are far out in a star, it is so thin there
        }
    }
}

TEST("space/the entropy that gas has at first is kept beside its place, in the lightest and in the heaviest star") {
    for (const float mass : {0.1f, 1.0f, 10.0f, 60.0f}) {
        ImpactParams p;
        p.particleCount = 4000;
        p.bodies = {{BodyType::Star, mass}};
        ScenarioBuilder builder;
        builder.stage(p);
        std::vector<ParticleInit> gas;
        builder.particles(gas);
        const std::vector<uint32_t> homes = builder.homes();
        CHECK(!gas.empty() && homes.size() == 2 * gas.size());
        double least = 1e9, most = -1e9, off = 0;
        for (size_t i = 0; i < gas.size(); ++i) {
            const double has = gasEntropy(gas[i].foundRho, 1e-6f * gas[i].tempK);
            least = std::min(least, has);
            most = std::max(most, has);
            off = std::max(off, std::abs(has - (HOME_ENTROPY_FROM + HOME_ENTROPY / 65535.0 * (homes[2 * i + 1] >> 16))));
        }
        std::printf("    %.1f Suns: %.1f to %.1f, kept to %.4f\n", mass, least, most, off);
        CHECK(least > HOME_ENTROPY_FROM + 1 && most < HOME_ENTROPY_FROM + HOME_ENTROPY - 1);
        CHECK(off < 0.001);
    }
}

TEST("space/the sky has light everywhere around a star, and the star is a disc with grain on it") {
    View v(4096, {{BodyType::Star, 1.0f}});
    if (!v.ok) return;
    const std::vector<uint8_t> px = v.rested();
    // The sky is made once for a box around the eye. A side or a strip of it that stayed empty would be black.
    int tiles = 0, dark = 0;
    for (uint32_t ty = 0; ty < kHigh / kTile; ++ty)
        for (uint32_t tx = 0; tx < kWide / kTile; ++tx) {
            int most = 0;
            for (uint32_t y = ty * kTile; y < (ty + 1) * kTile; ++y)
                for (uint32_t x = tx * kTile; x < (tx + 1) * kTile; ++x) most = std::max(most, brightness(px, x, y));
            ++tiles;
            dark += most < 40;
        }
    // The star is framed in the middle.
    double sum = 0, squares = 0, inside = 0, outside = 0;
    const int n = 60;
    for (int y = -n / 2; y < n / 2; ++y)
        for (int x = -n / 2; x < n / 2; ++x) {
            const double b = brightness(px, uint32_t(int(kWide) / 2 + x), uint32_t(int(kHigh) / 2 + y));
            sum += b;
            squares += b * b;
        }
    const double mean = sum / (n * n), spread = std::sqrt(std::max(squares / (n * n) - mean * mean, 0.0));
    for (uint32_t y = 0; y < kHigh; ++y)
        for (uint32_t x = 0; x < kWide; ++x) (std::hypot(double(x) - kWide / 2.0, double(y) - kHigh / 2.0) < 0.2 * kHigh ? inside : outside) += brightness(px, x, y);
    // As long as it is whole it ends in a sharp rim. Its particles alone fade out over a dozen dots.
    int rim = 0;
    for (uint32_t y = kHigh / 2 - 20; y < kHigh / 2 + 20; ++y) {
        int most = 0;
        for (uint32_t x = kWide / 2 + kHigh / 8; x < kWide / 2 + kHigh / 2; ++x) most = std::max(most, std::abs(brightness(px, x, y) - brightness(px, x + 2, y)));
        rim += most;
    }
    const double glow = inside / (3.14159 * 0.04 * kHigh * kHigh), sky = outside / (double(kWide) * kHigh);
    std::printf("    %d of %d parts dark, the star %.0f of 765 bright, give or take %.0f, %.0f on average and all else %.0f, a step of %d at its rim\n", dark, tiles, mean, spread, glow, sky, rim / 40);
    CHECK(dark == 0);
    CHECK(mean > 250 && spread > 8);
    CHECK(glow > 3 * sky);
    CHECK(rim / 40 > 60);
    CHECK(v.engine.device().validationErrors() == 0);
}

TEST("space/a phone that is busy draws a smaller picture, and it looks the same") {
    // Grain, rim and arcs have sizes that go by the display, and the sky keeps its light.
    std::vector<uint8_t> px[2];
    double light[2] = {}, stars[2] = {};
    for (int k = 0; k < 2; ++k) {
        View v(4096, {{BodyType::Star, 1.0f}, {BodyType::Hole, 1e3f, 0.3f, {-14.0f, 0, 0}, {}}}, k ? 0.68f : 1.0f);
        if (!v.ok) return;
        px[k] = v.rested();
        stars[k] = points(px[k]);
        for (uint32_t y = 0; y < kHigh; ++y)
            for (uint32_t x = 0; x < kWide; ++x) light[k] += brightness(px[k], x, y) / (3.0 * kWide * kHigh);
        CHECK(v.engine.device().validationErrors() == 0);
    }
    std::printf("    of 255: %.2f apart, %.2f and %.2f bright, the points in the sky %.2f and %.2f\n", apart(px[0], px[1]), light[0], light[1], stars[0], stars[1]);
    CHECK(apart(px[0], px[1]) < 6);  // the points of light are softer
    // Up to a step of 255 is lost where the software GPU cuts off digits when it mixes neighbors, as it does on ARM.
    CHECK(std::abs(light[1] - light[0]) < 0.05 * light[0] + 1);
    CHECK(std::abs(stars[1] / stars[0] - 1) < 0.15);
}

TEST("space/a star that waits for START boils in every dot and leaves the GPU time, until something moves") {
    View v(4000, {{BodyType::Star, 1}});
    if (!v.ok) return;
    Engine& e = v.engine;
    e.attachOffscreen(kWide / 4, kHigh / 4, 1.0f);  // a GPU that takes too long for every dot draws fewer, and one in software would
    const std::vector<uint8_t> before = v.rested();
    CHECK(e.published().telemetry.renderScale == 1 && e.targetFps() <= 20);
    v.frames(20);
    CHECK(apart(before, e.readPixels()) > 0.05);
    e.post([](Engine& g) {
        g.touchDown(100, 100);
        g.touchMove(130, 90);
    });
    v.frames(2);
    CHECK(e.targetFps() >= 60);
    e.post([](Engine& g) { g.touchUp(0, 0); });
    v.rested();
    CHECK(e.published().telemetry.renderScale == 1 && e.targetFps() <= 20);
}

TEST("space/a star beside the middle of the picture ends where its gas does") {
    View v(4096, {{BodyType::Star, 1.0f}});
    if (!v.ok) return;
    v.engine.post([](Engine& g) { g.setGasSoftness(1); });  // or its threads have edges as sharp as its rim
    // Where the rim is on either side of it, as angles from the middle of the picture.
    const auto rim = [&](int from) {
        const std::vector<uint8_t> px = v.rested();
        const CameraMatrices m = v.engine.camera().matrices();
        double at[2] = {};
        for (int side = 0; side < 2; ++side) {
            int most = 0, where = 0;
            for (int x = 40; x < 200; ++x) {
                int step = 0;
                for (uint32_t y = kHigh / 2 - 12; y < kHigh / 2 + 12; ++y) {
                    const int in = from + (side ? x : -x), out = in + (side ? 3 : -3);
                    if (in < 0 || out < 0 || in >= int(kWide) || out >= int(kWide)) continue;
                    step += std::min(std::abs(brightness(px, uint32_t(in), y) - brightness(px, uint32_t(out), y)), 100);  // a bright dot in the sky counts little
                }
                if (step > most) most = step, where = from + (side ? x + 1 : -x - 1);
            }
            at[side] = std::atan((where - kWide / 2.0) / (0.5 * m.projScale * kHigh));
        }
        return std::pair{at[0], at[1]};
    };
    const auto [left, right] = rim(kWide / 2);
    v.engine.post([](Engine& g) { g.pinch(1, 190, 0); });
    const auto [in, out] = rim(kWide / 2 + 190);
    // The eye only went aside, so the star is farther away now.
    const double far = std::atan(190 / (0.5 * v.engine.camera().matrices().projScale * kHigh)), due = std::asin(std::sin(0.5 * (right - left)) * std::cos(far));
    std::printf("    from %.2f to %.2f degrees in the middle, %.2f to %.2f with its middle at %.2f, due %.2f to %.2f\n", left * 57.3, right * 57.3, in * 57.3,
                out * 57.3, far * 57.3, (far - due) * 57.3, (far + due) * 57.3);
    CHECK(std::abs(left + right) < 0.01 && right - left > 0.2 && far > 0.2);
    CHECK_NEAR(in, far - due, 0.025 * due);
    CHECK_NEAR(out, far + due, 0.025 * due);
}

TEST("space/two stars that meet, or a planet beside a black hole, look the same live, played back and out of a file") {
    const auto seenBy = [](View& v, double hours) {
        v.engine.post([=](Engine& g) { g.scrubTo(hours); });
        return v.rested();
    };
    const std::vector<PlacedBody> stars = {{BodyType::Star, 1.0f, 0.3f, {-1.0f, 0, 0}, {0.6f, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {1.0f, 0, 0}, {-0.6f, 0, 0}}};
    const std::vector<PlacedBody> planet = {{BodyType::Hole, 9.55e-4f}, {BodyType::Planet, 1.0f, 0.3f, {5.0f, 0, 0}, {-7.0f, 5.0f, 0}}};
    // The stars before the shock breaks out at their far sides. That takes less time than lies between two recorded moments, and
    // in between the heat goes evenly from one to the other: played back such a side gets hot a little earlier than it did.
    for (const auto& [scene, until] : {std::pair{stars, 0.25}, std::pair{planet, 0.35}}) {
        View v(4096, scene);
        if (!v.ok) return;
        Engine& e = v.engine;
        v.frames(50);  // gas boils on the setup page as well, and goes on from there
        e.post([](Engine& g) { g.start(); });
        for (int i = 0; i < 4000 && units::hours(e.recorder().endTime()) < until; ++i) v.frames(1);
        e.post([](Engine& g) { g.pause(); });
        v.frames(3);
        e.waitForAnalysis();
        const std::vector<uint8_t> live = v.rested();
        // Whoever looks on live may be ahead of the last moment kept. A file gets what is there at its end as well.
        const double now = e.frameClock().hours, end = std::min(now, units::hours(e.recorder().endTime()));
        const std::vector<uint8_t> played = seenBy(v, end), before = seenBy(v, 0.1), first = seenBy(v, 0.02);

        SavedRun run;
        e.post([&](Engine& g) { run = g.capture(); });
        v.frames(1);
        const std::string path = (std::filesystem::temp_directory_path() / ("theia-space-test-" + std::to_string(getpid()) + ".run")).string();
        std::atomic<float> progress;
        CHECK(writeRun(path, std::move(run), progress) == RunFile::Ok);
        CHECK(readRun(path, run) == RunFile::Ok);
        std::filesystem::remove(path);
        View other(4096, {{BodyType::Star, 1.0f}});
        if (!other.ok) return;
        other.engine.post([&](Engine& g) { g.open(run); });
        other.frames(1);
        const std::vector<uint8_t> opened = seenBy(other, now), openedEnd = seenBy(other, end), openedFirst = seenBy(other, 0.02);

        std::printf("    at %.3f h, of 255: live and out of the file %.2f apart, played back and out of it %.2f at %.3f h and %.2f right after the start, an earlier hour %.1f\n",
                    now, apart(live, opened), apart(played, openedEnd), end, apart(first, openedFirst), apart(played, before));
        CHECK(apart(played, before) > 5);
        CHECK(apart(live, opened) < 4 && apart(played, openedEnd) < 0.5 && apart(first, openedFirst) < 0.5);
        CHECK(e.device().validationErrors() == 0 && other.engine.device().validationErrors() == 0);
    }
}

TEST("space/each of eight stars has its own color where layers are told apart, live and played back, and a face of its own") {
    constexpr int kStars = 8;
    std::vector<PlacedBody> ring;
    for (int k = 0; k < kStars; ++k) ring.push_back({BodyType::Star, 1.0f, 0.3f, {4.2f * std::cos(k * 0.7853982f), 4.2f * std::sin(k * 0.7853982f), 0}, {}});
    View v(8192, ring, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.snap(CameraSnap::Top); });
    v.frames(120);
    const std::vector<uint8_t> faces = e.readPixels();
    using Patch = std::array<double, 3>;
    // What lies around the middle of each star, `reach` dots to either side. Seen from above, the first one is at the right.
    const auto spotOf = [&](int k) {
        float x = 0, y = 0, depth = 0;
        e.camera().matrices().project({ring[size_t(k)].pos.x, ring[size_t(k)].pos.y, 0}, x, y, depth);
        return std::array{x, y};
    };
    const auto colors = [&](const std::vector<uint8_t>& px) {
        std::array<Patch, kStars> out{};
        for (int k = 0; k < kStars; ++k) {
            const auto [x, y] = spotOf(k);
            for (int dy = -9; dy < 9; ++dy)
                for (int dx = -9; dx < 9; ++dx)
                    for (size_t c = 0; c < 3; ++c) out[size_t(k)][c] += px[4 * (size_t(y + float(dy)) * kWide + size_t(x + float(dx))) + c] / 324.0;
        }
        return out;
    };
    // The same eight stand in the same places, but in another order, and at last in the first one again. No time goes by, or they
    // would boil on.
    double boils = 0, differs = 255;
    for (const int by : {2, 4, 6, 0}) {
        ImpactParams p = e.staging().params;
        p.bodies = ring;
        std::rotate(p.bodies.begin(), p.bodies.begin() + by, p.bodies.end());
        e.post([=](Engine& g) { g.setParams(p); });
        for (int i = 0; i < 20; ++i) e.frame(v.now);
        const std::vector<uint8_t> px = e.readPixels();
        for (int k = 0; k < kStars; ++k) {
            const auto [x, y] = spotOf(k);
            double change = 0;
            for (int dy = -9; dy < 9; ++dy)
                for (int dx = -9; dx < 9; ++dx)
                    for (size_t c = 0; c < 3; ++c) {
                        const size_t i = 4 * (size_t(y + float(dy)) * kWide + size_t(x + float(dx))) + c;
                        change += std::abs(int(px[i]) - int(faces[i])) / (3 * 324.0);
                    }
            if (by) differs = std::min(differs, change);
            else boils = std::max(boils, change);
        }
    }
    std::printf("    another star in its place looks another way by %.1f of 255 at least, the same one by %.1f at most\n", differs, boils);
    CHECK(differs > 2 * boils);
    // The color of the key that comes closest, by its hue.
    const auto named = [](const Patch& p) {
        int best = -1;
        double closest = 0;
        for (int k = 0; k < kStars; ++k) {
            const uint32_t key = legendColor(VIEW_MATERIAL, (2 * float(k) + 0.5f) / 4, false);
            const Patch q{double(key >> 16 & 255), double(key >> 8 & 255), double(key & 255)};
            const double like = (p[0] * q[0] + p[1] * q[1] + p[2] * q[2]) / std::sqrt((p[0] * p[0] + p[1] * p[1] + p[2] * p[2]) * (q[0] * q[0] + q[1] * q[1] + q[2] * q[2]));
            if (like > closest) closest = like, best = k;
        }
        return best;
    };
    e.post([](Engine& g) { g.setViewMode(VIEW_MATERIAL); g.start(); });
    for (int i = 0; i < 4000 && units::hours(e.recorder().endTime()) < 0.05; ++i) v.frames(1);
    e.post([](Engine& g) { g.pause(); });
    v.frames(20);
    const auto live = colors(e.readPixels());
    e.post([](Engine& g) { g.scrubTo(0.02); });
    v.frames(20);
    const auto played = colors(e.readPixels());
    for (int k = 0; k < kStars; ++k) {
        const Patch &a = live[size_t(k)], &b = played[size_t(k)];
        std::printf("    star %d: live %3.0f %3.0f %3.0f, as number %d of the key, played back %3.0f %3.0f %3.0f, as number %d\n", k + 1, a[0], a[1], a[2], named(a) + 1,
                    b[0], b[1], b[2], named(b) + 1);
        CHECK(named(a) == k && named(b) == k);
    }
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/a star looks the same whether or not there is another one behind it") {
    // Seen from above. The first star is nearer to the eye, whichever of the two has the higher number.
    for (const bool first : {true, false}) {
        const auto pair = [&](float aside) {
            // They fly apart, up and down in the picture: the ways ahead of them are drawn, and must not lie where it is looked at.
            std::vector<PlacedBody> two = {{BodyType::Star, 1.0f, 0.3f, {0.45f, 0, 2.5f}, {0, 400, 0}}, {BodyType::Star, 1.0f, 0.3f, {-0.45f - aside, 0, -2.5f}, {0, -400, 0}}};
            if (!first) std::swap(two[0], two[1]);
            return two;
        };
        View v(8192, pair(0), 1);
        if (!v.ok) return;
        Engine& e = v.engine;
        e.post([](Engine& g) { g.snap(CameraSnap::Top); });
        v.frames(120);
        const CameraPose pose = e.camera().pose();
        std::array<float, 3> front{}, behind{};  // their middles, and how far from there it is looked at: up to their rims
        const auto seen = [&](float aside) {
            ImpactParams p = e.staging().params;
            p.bodies = pair(aside);
            e.post([=](Engine& g) { g.setParams(p); g.snap(CameraSnap::Manual); });
            v.frames(2);
            const auto where = [&](bool near) { return e.staging().bodies[near == first ? 0 : 1].pos; };  // counted from the middle of all matter
            const_cast<Camera&>(e.camera()).jumpTo({where(true), 9.0, pose.yaw, pose.pitch});
            v.frames(20);
            const CameraMatrices m = e.camera().matrices();
            for (const bool near : {true, false}) {
                float depth = 0;
                std::array<float, 3>& o = near ? front : behind;
                m.project(toFloat(where(near)), o[0], o[1], depth);
                o[2] = 0.8f / m.pixelSize(depth);
            }
            return e.readPixels();
        };
        const std::vector<uint8_t> alone = seen(9), covers = seen(0);
        // How much the two pictures of the star in front differ where the other one is behind it, and beside that: its gas boils.
        double sum[2] = {};
        int dots[2] = {};
        for (uint32_t y = 0; y < kHigh; ++y)
            for (uint32_t x = 0; x < kWide; ++x) {
                const auto from = [&](const std::array<float, 3>& o) { return std::hypot(float(x) + 0.5f - o[0], float(y) + 0.5f - o[1]) / o[2]; };
                if (from(front) > 1) continue;
                const bool in = from(behind) < 1.5f;
                ++dots[in];
                sum[in] += std::abs(brightness(covers, x, y) - brightness(alone, x, y)) / 3.0;
            }
        const double there = sum[1] / dots[1], beside = sum[0] / dots[0];
        std::printf("    the %s star: another one behind it changes %d dots by %.1f of 255, and %d beside that by %.1f\n", first ? "first" : "second", dots[1], there, dots[0], beside);
        CHECK(dots[0] > 2000 && dots[1] > 2000);
        CHECK(there < 1.5 * beside);
        CHECK(e.device().validationErrors() == 0);
    }
}

TEST("space/cut open, a star has an even edge and hides no more of the one behind it than its own half") {
    // Two blue giants, seen from a little above, before a dark sky. They fly apart to the sides.
    View v(8192, {{BodyType::Star, 10.0f, 0.3f, {4.4f, 0, 0}, {0, 400, 0}}, {BodyType::Star, 10.0f, 0.3f, {-4.4f, 0, 0}, {0, -400, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.setCutOpen(true); g.snap(CameraSnap::Manual); });
    v.frames(120);
    const auto starAt = [](const std::vector<uint8_t>& px, float x, float y) {
        const uint8_t* c = &px[4 * (size_t(y) * kWide + size_t(x))];
        return c[2] > 0.6f * c[0] && c[2] > 60;  // in its spots as well
    };
    float x, y, depth;
    const_cast<Camera&>(e.camera()).jumpTo({{}, 26.0, 0, 0.7});
    v.frames(20);
    std::vector<uint8_t> px = e.readPixels();
    int edge = 0, dents = 0;
    for (const BodyState& b : e.staging().bodies)
        for (int k = 0; k < 360; ++k) {
            const double turn = k * kPi / 180, out = 0.78 * b.radius;  // with so few particles its gas ends at 0.82
            e.camera().matrices().project({float(b.pos.x + out * std::cos(turn)), float(b.pos.y + out * std::sin(turn)), 0}, x, y, depth);
            ++edge;
            dents += !starAt(px, x, y);
        }
    // Lower down, the edge of the first lies over the second: from the middle of one to that of the other there is star.
    const_cast<Camera&>(e.camera()).jumpTo({{}, 26.0, 0, 0.3});
    v.frames(20);
    px = e.readPixels();
    float front, behind;
    e.camera().matrices().project(toFloat(e.staging().bodies[0].pos), x, front, depth);
    e.camera().matrices().project(toFloat(e.staging().bodies[1].pos), x, behind, depth);
    int dots = 0, holes = 0;
    for (float down = behind + 5; down < front - 5; ++down)
        for (float across = x - 40; across < x + 40; ++across) ++dots, holes += !starAt(px, across, down);
    std::printf("    %d of %d places along the edges are missing, and %d of %d dots between the two\n", dents, edge, holes, dots);
    CHECK(dents == 0);
    CHECK(dots > 3000);
    CHECK(holes == 0);
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/the grid ends at the face of a star or planet that is cut open, and shows through it nowhere") {
    // Both lie in one plane. With so few particles the edge of a star is frayed, so its face is looked at up to where it is whole.
    for (const BodyType type : {BodyType::Star, BodyType::Planet}) {
        View v(8192, {{type, 1.0f}}, 1);
        if (!v.ok) return;
        Engine& e = v.engine;
        e.post([](Engine& g) { g.setCutOpen(true); g.snap(CameraSnap::Manual); });
        v.frames(60);
        const float radius = float(e.staging().bodies[0].radius);
        int face = 0, through = 0, beside = 0;
        for (const double yaw : {0.3, 1.2, 2.4}) {
            const_cast<Camera&>(e.camera()).setMost(1e5);
            const_cast<Camera&>(e.camera()).jumpTo({{}, 7.0 * radius, yaw, 0.2 + 0.25 * yaw});
            std::array<std::vector<uint8_t>, 3> px;  // twice without, once with it: the gas of a star that waits never rests
            for (size_t k = 0; k < px.size(); ++k) {
                e.post([k](Engine& g) { g.setOverlays(k < 2 ? 0 : OVERLAY_GRID); });
                v.frames(20);
                px[k] = e.readPixels();
            }
            const CameraMatrices m = e.camera().matrices();
            const float step = 0.5f * m.pixelSize(7.0f * radius), reach = 2.0f * radius;
            for (float a = -reach; a < reach; a += step)
                for (float b = -reach; b < reach; b += step) {
                    const float out = std::hypot(a, b) / radius;
                    float x, y, depth;
                    if ((out > 0.65f && out < 1.4f) || !m.project({a, b, 0}, x, y, depth) || x < 0 || y < 0 || x >= float(kWide) || y >= float(kHigh)) continue;
                    const size_t i = 4 * (size_t(y) * kWide + size_t(x));
                    int moved = 0, grid = 0;
                    for (size_t c = 0; c < 3; ++c) {
                        moved = std::max(moved, std::abs(px[1][i + c] - px[0][i + c]));
                        grid = std::max(grid, std::abs(px[2][i + c] - px[1][i + c]));
                    }
                    face += out < 1;
                    (out < 1 ? through : beside) += grid > moved + 8;
                }
        }
        std::printf("    %s: the grid shows at %d of %d places in the face, and at %d beside it\n", type == BodyType::Star ? "star" : "planet", through, face, beside);
        CHECK(face > 20000 && beside > 2000);
        CHECK(through == 0);
        CHECK(e.device().validationErrors() == 0);
    }
}

TEST("space/a star of a few dots is no dark spot in its own glow") {
    for (const float suns : {0.3f, 1.0f, 10.0f}) {
        View v(4096, {{BodyType::Star, suns}}, 1);
        if (!v.ok) return;
        Engine& e = v.engine;
        e.post([](Engine& g) { g.snap(CameraSnap::Manual); });
        v.frames(60);
        for (const float wide : {2.0f, 3.0f, 4.5f}) {  // its radius, in dots
            const CameraPose pose = e.camera().pose();
            const_cast<Camera&>(e.camera()).setMost(1e5);
            const_cast<Camera&>(e.camera()).jumpTo({{}, e.staging().bodies[0].radius / (wide * e.camera().matrices().pixelSize(1)), pose.yaw, pose.pitch});
            v.frames(6);
            const std::vector<uint8_t> px = e.readPixels();
            float mx, my, depth;
            e.camera().matrices().project({}, mx, my, depth);
            double sum[2] = {};
            int dots[2] = {};
            for (uint32_t y = uint32_t(my) - 20; y < uint32_t(my) + 20; ++y)
                for (uint32_t x = uint32_t(mx) - 20; x < uint32_t(mx) + 20; ++x) {
                    const float away = std::hypot(float(x) + 0.5f - mx, float(y) + 0.5f - my) / wide;
                    const int k = away > 0.4f && away < 0.8f ? 0 : away > 1.3f && away < 1.8f ? 1 : 2;
                    if (k < 2) ++dots[k], sum[k] += brightness(px, x, y) / 3.0;
                }
            const double on = sum[0] / dots[0], beside = sum[1] / dots[1];
            std::printf("    %g Suns, %g dots wide: light of %.0f of 255 on it, %.0f beside it\n", suns, 2 * wide, on, beside);
            CHECK(on > beside);
        }
        CHECK(e.device().validationErrors() == 0);
    }
}

// Planets beside stars have no particles: all of them is drawn, see globe.glsl.
void lookAt(Engine& e, const Vec3f& target, double distance, const Vec3f& eye) {
    const Vec3f back = normalize(eye - target);
    Camera& camera = const_cast<Camera&>(e.camera());
    camera.setMost(1e5);
    camera.jumpTo({toDouble(target), distance, std::atan2(double(back.y), double(back.x)), std::asin(double(back.z))});
}

TEST("space/a planet beside a star has a day and a night, is dark before that star and hidden behind it") {
    View v(4096, {{BodyType::Star, 1.0f}, {BodyType::Planet, 1.0f, 0.3f, {3.0f, 0, 0}, {0, 0.5f, 0}}, {BodyType::Planet, 1.0f, 0.3f, {-215.0f, 0, 0}, {0, 0.05f, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.snap(CameraSnap::Manual); });
    v.frames(60);
    const std::vector<BodyState> bodies = e.staging().bodies;
    const float dots = 60;
    double red[2] = {}, blue[2] = {};
    for (const size_t k : {size_t(1), size_t(2)}) {  // from beside it, so that half of it is lit
        const BodyState& b = bodies[k];
        const Vec3f sun = toFloat(normalize(bodies[0].pos - b.pos)), at = toFloat(b.pos);
        lookAt(e, at, b.radius / (dots * e.camera().matrices().pixelSize(1)), at + Vec3f{-sun.y, sun.x, 0});
        v.frames(6);
        const std::vector<uint8_t> px = e.readPixels();
        const CameraMatrices m = e.camera().matrices();
        float mx, my, depth;
        CHECK(m.project(at, mx, my, depth));
        const float way = dot(sun, m.right) > 0 ? 1.0f : -1.0f;
        double sum[4] = {};
        int many[4] = {};
        for (uint32_t y = uint32_t(my - 2 * dots); y < uint32_t(my + 2 * dots); ++y)
            for (uint32_t x = uint32_t(mx - 2 * dots); x < uint32_t(mx + 2 * dots); ++x) {
                const float right = (float(x) + 0.5f - mx) / dots, away = std::hypot(right, (float(y) + 0.5f - my) / dots);
                const int part = away > 1.25f && away < 1.8f ? 2 : away > 1.015f && away < 1.035f && right * way > 0.5f ? 3 : away > 0.95f ? 4 : right * way > 0.3f ? 0 : right * way < -0.3f ? 1 : 4;
                if (part == 4) continue;
                ++many[part], sum[part] += brightness(px, x, y) / 3.0;
                if (part == 0) red[k - 1] += px[4 * (size_t(y) * kWide + x)], blue[k - 1] += px[4 * (size_t(y) * kWide + x) + 2];
            }
        const double day = sum[0] / many[0], night = sum[1] / many[1], sky = sum[2] / many[2], air = sum[3] / many[3];
        std::printf("    %.0f radii from its star: light of %.0f of 255 by day, %.0f by night, %.0f in the air above its rim, %.0f beside it, red %.2f of blue\n",
                    length(bodies[0].pos - b.pos), day, night, air, sky, red[k - 1] / blue[k - 1]);
        CHECK(day > 40 && day > 3 * night);
        CHECK(night < sky + 5);  // it hides what is behind it
        if (k == 2) CHECK(air > sky + 20);
    }
    CHECK(red[0] > 3 * blue[0]);     // molten rock
    CHECK(blue[1] > 0.8 * red[1]);  // seas, land and clouds
    double middle[2] = {}, disc[2] = {};
    for (const int behind : {0, 1}) {
        const Vec3f star = toFloat(bodies[0].pos), planet = toFloat(bodies[1].pos);
        lookAt(e, star, 40, behind ? star + star - planet : planet);
        v.frames(6);
        const std::vector<uint8_t> px = e.readPixels();
        float mx, my, depth;
        CHECK(e.camera().matrices().project(planet, mx, my, depth));
        middle[behind] = brightness(px, uint32_t(mx), uint32_t(my)) / 3.0;
        for (int k = 0; k < 16; ++k) disc[behind] += brightness(px, uint32_t(mx + 7 * std::cos(k * kPi / 8)), uint32_t(my + 7 * std::sin(k * kPi / 8))) / 48.0;
    }
    std::printf("    before its star: light of %.0f, %.0f around it; behind it: %.0f and %.0f\n", middle[0], disc[0], middle[1], disc[1]);
    CHECK(middle[0] < 0.3 * disc[0]);
    CHECK(middle[1] > 0.6 * disc[1]);  // the face of the star is not equally bright everywhere
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/a planet by a black hole is seen where its name says, and as a ring right behind it") {
    // So near that hole the planet has melted: it glows all over.
    View v(2048, {{BodyType::Hole, 1e5f}, {BodyType::Planet, 8.0f, 0.3f, {-30.0f, 5.0f, 0}}, {BodyType::Star, 1.0f, 0.3f, {0, 0, 400.0f}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(20);
    e.post([](Engine& g) { g.snap(CameraSnap::Manual); g.start(); });  // there are no lines around bodies then
    for (int i = 0; i < 400 && e.mode() == RunMode::Staged; ++i) v.frames(1);
    e.post([](Engine& g) { g.pause(); });
    v.frames(10);
    const SceneBody* body = e.scene().find(e.staging().bodies[1].id);
    CHECK(body && body->kind == ClumpKind::Planet);
    if (!body) return;
    const Vec3f hole = e.scene().holes[0].pos, planet = body->pos;
    const auto glow = [](const std::vector<uint8_t>& px, float x, float y) {
        const uint8_t* p = &px[4 * (size_t(y) * kWide + size_t(x))];
        return std::max(double(p[0]) - 1.2 * p[2] - 30, 0.0);
    };
    // From beyond the hole it is a point beside where it is. From close by it is a ball, whether that hole is behind the eye or beside it.
    struct Eye { const char* name; Vec3f target; double distance; Vec3f from; float within; };
    for (const Eye& eye : {Eye{"from beyond the hole", hole, 30, hole + Vec3f{1, 0, 0}, 16}, Eye{"with the hole behind", planet, 0.12, planet + normalize(hole - planet), 90},
                           Eye{"with the hole beside", planet, 0.12, planet + normalize(cross(hole - planet, {0, 0, 1})), 90}}) {
        lookAt(e, eye.target, eye.distance, eye.from);
        v.frames(3);
        const std::vector<uint8_t> px = e.readPixels();
        const CameraMatrices m = e.camera().matrices();
        float mx, my, x0, y0, depth;
        CHECK(m.project(planet, mx, my, depth) && m.onDisplay(planet, x0, y0, depth));
        double sum = 0, x1 = 0, y1 = 0;
        for (float y = my - eye.within; y < my + eye.within; ++y)
            for (float x = mx - eye.within; x < mx + eye.within; ++x) {
                const double light = glow(px, x, y);
                sum += light, x1 += light * (std::floor(x) + 0.5), y1 += light * (std::floor(y) + 0.5);
            }
        const double off = std::hypot(x1 / sum - mx, y1 / sum - my), bent = std::hypot(x0 - mx, y0 - my);
        std::printf("    %s: %.1f dots from where its name says, light is bent by %.1f\n", eye.name, off, bent);
        CHECK(sum > 500 && off < 0.08 * eye.within + 1);
        if (eye.distance > 1) CHECK(bent > 5);
    }
    // Right behind the hole there is no side that its light would rather come by.
    lookAt(e, hole, 30, hole + hole - planet);
    v.frames(3);
    const std::vector<uint8_t> px = e.readPixels();
    const CameraMatrices m = e.camera().matrices();
    float mx, my, depth;
    CHECK(m.project(hole, mx, my, depth));
    const float behind = length(planet - hole), ring = std::sqrt(2 * e.scene().holes[0].horizon * 30 * behind / (30 + behind)) / m.pixelSize(30);
    int lit = 0;
    for (int k = 0; k < 72; ++k) {
        double most = 0;
        for (float r = 0.9f * ring; r < 1.15f * ring; r += 0.5f) most = std::max(most, glow(px, mx + r * std::cos(k * float(kPi) / 36), my + r * std::sin(k * float(kPi) / 36)));
        lit += most > 60;
    }
    std::printf("    right behind it: %d of 72 parts of a ring of %.0f dots around the hole are lit\n", lit, ring);
    CHECK(lit > 68);
    CHECK(e.device().validationErrors() == 0);
}

// By how much light has turned that comes to an eye resting `here` horizons away from a hole, at `angle` from the middle of it:
// u = 1 / distance follows u'' = 3/2 u^2 - u over the angle that it has gone around the hole. 0 for light from the hole itself.
// `at` hears where it has been: how far around, and u there.
template <class At>
double turnedBy(double here, double angle, const At& at) {
    double u = 1 / here, v = u * std::sqrt(1 - u) / std::tan(angle), gone = 0;
    const double h = 2e-3;
    const auto pull = [](double w) { return 1.5 * w * w - w; };
    for (; gone < 40; gone += h) {
        at(gone, u);
        const double k1 = pull(u), l1 = v, k2 = pull(u + h / 2 * l1), l2 = v + h / 2 * k1, k3 = pull(u + h / 2 * l2), l3 = v + h / 2 * k2, k4 = pull(u + h * l3), l4 = v + h * k3;
        const double next = u + h / 6 * (l1 + 2 * l2 + 2 * l3 + l4);
        v += h / 6 * (k1 + 2 * k2 + 2 * k3 + k4);
        if (next >= 1) return 0;
        if (next <= 0) return gone + h * u / (u - next) - (kPi - angle);
        u = next;
    }
    return 0;
}
double turnedBy(double here, double angle) {
    return turnedBy(here, angle, [](double, double) {});
}

TEST("space/the sky around a black hole is bent as the exact way of light says, for an eye right beside it too") {
    struct Look {
        double here, angle;
    };
    std::vector<Look> looks;
    std::vector<Vec4f> cases;
    const auto take = [&](double here, double degrees) {
        const double a = degrees * kPi / 180;
        looks.push_back({here, degrees});
        cases.push_back({float(here), float(std::cos(a)), float(std::sin(a)), 0});
    };
    for (double here : {2.5, 3.3, 5.4, 8.0, 18.0, 60.0, 400.0}) {
        const double shadow = std::acos((1 - 1.5 / here) * std::sqrt(1 + 3 / here)) * 180 / kPi;
        for (double wider : {1.02, 1.1, 1.3, 2.0}) take(here, shadow * wider);
        for (double degrees : {45, 60, 75, 85, 95, 105, 120, 135, 150, 165, 178})
            if (degrees > 1.02 * shadow) take(here, degrees);
    }
    const size_t exact = looks.size();
    for (double here : {1.7, 2.0, 2.2, 2.5, 3.3, 5.4, 18.0}) take(here, 89.99), take(here, 90.01);
    // Up to where the dark goes, one percent to either side. Nearer than 1.5 horizons it goes on behind the eye.
    const size_t rim = looks.size();
    for (double here : {1.001, 1.01, 1.1, 1.3, 1.7, 2.5, 5.4, 18.0, 400.0}) {
        const double wide = std::asin(1.5 * std::sqrt(3 * (1 - 1 / here)) / here) * 180 / kPi, last = here > 1.5 ? wide : 180 - wide, by = 0.01 * wide;
        take(here, last - by), take(here, last + by);
    }
    const size_t inside = looks.size();
    for (double here : {0.0, 1e-9, 0.2, 0.7, 0.9999, 1.0})
        for (double degrees : {0, 30, 90, 150, 180}) take(here, degrees);
    const std::vector<Vec4f> turned = test::ask(kLensSpv, gpu::FrameUniforms{}, cases);
    double worst[2] = {};
    for (size_t i = 0; i < exact; ++i) {
        const double want = turnedBy(looks[i].here, looks[i].angle * kPi / 180), off = std::abs(turned[i].x - want);
        double& most = worst[looks[i].here > 5];
        most = std::max(most, (off - 1e-4) / want);
        if (off > (looks[i].here > 5 ? 0.015 : 0.03) * want + 1e-4)
            std::printf("    from %.1f horizons away at %.1f degrees: %.3f degrees, should be %.3f\n", looks[i].here, looks[i].angle, turned[i].x * 180 / kPi, want * 180 / kPi);
    }
    double edge = 0;
    for (size_t i = exact; i < rim; i += 2) edge = std::max(edge, std::abs(double(turned[i].x) - turned[i + 1].x) * 180 / kPi);
    std::printf("    %.1f percent off from 2.5 to 5 horizons away, %.1f from there on. Right beside the hole a step of %.3f degrees\n", 100 * worst[0], 100 * worst[1], edge);
    CHECK(exact > 80);
    CHECK_LT(worst[0], 0.03);
    CHECK_LT(worst[1], 0.015);
    CHECK_LT(edge, 0.1);  // no crease in the sky
    for (size_t i = rim; i < inside; ++i) {
        const bool seen = turned[i].y > 0, should = (i - rim) % 2 == 1;
        if (seen != should) std::printf("    from %.3f horizons away at %.2f degrees one sees %s\n", looks[i].here, looks[i].angle, seen ? "the sky" : "nothing");
        CHECK(seen == should);
    }
    for (size_t i = inside; i < looks.size(); ++i) CHECK(turned[i].y < 0 && std::abs(turned[i].x) < 100);  // fallen in: dark all around
    CHECK_VALIDATION();
}

// Gas, planets, names and lines go by one rule, the sky and the dark by another. Were one of them wrong, a star and its name would
// part ways beside a hole, or both would sit beside the light that they throw on the sky.
TEST("space/what is near a black hole is seen where the exact way of light says, in the picture and for names") {
    struct Look {
        Vec3f at, seen;  // seen: the direction
        bool close;      // beside the eye
    };
    const Vec3f hole{3.0f, -20.0f, 7.0f}, out = normalize(Vec3f{0.6f, -0.7f, 0.3f}), right = normalize(cross(out, {0, 0, 1}));  // out: from the hole to the eye
    const float size = 5.0f;
    double worst[2] = {}, sum[2] = {}, apart = 0, least = 1, most = 1;
    int many[2] = {}, drawnOut = 0;
    for (double here : {2.5, 3.0, 5.0, 12.0, 49.0}) {
        std::vector<Look> looks;
        std::vector<Vec4f> cases;
        const Vec3f eye = hole + out * float(here * size);
        const double shadow = std::asin(1.5 * std::sqrt(3 * (1 - 1 / here)) / here);
        const auto take = [&](const Look& one) { looks.push_back(one), cases.push_back({one.at.x, one.at.y, one.at.z, 1}); };
        for (double wider : {1.04, 1.1, 1.25, 1.6, 2.2, 3.5, 6.0, 12.0}) {
            const double angle = shadow * wider;
            const Vec3f side = right * float(std::cos(1.1 * wider)) + cross(right, out) * float(std::sin(1.1 * wider));  // each on another side of the hole
            const Vec3f seen = side * float(std::sin(angle)) - out * float(std::cos(angle));
            take({eye + seen * float(0.01 * here * size), seen, true});
            if (angle > 0.6 * kPi) continue;
            int step = 0;
            turnedBy(here, angle, [&](double gone, double u) {
                if (++step % 50 || gone > 0.99 * kPi || u < 2e-3 || u > 0.8) return;
                const Vec3f at = hole + (out * float(std::cos(gone)) + side * float(std::sin(gone))) * float(size / u);
                // Lengths toward the hole are longer than from afar. Close to the eye that is left out on purpose.
                if (length(at - eye) > 0.7 * here * size) take({at, seen, false});
            });
        }
        CameraMatrices m{};
        m.eye = eye, m.right = right, m.up = cross(right, out * -1.0f), m.holes[0] = {hole.x, hole.y, hole.z, size};
        gpu::FrameUniforms u{};
        u.camPos = {eye.x, eye.y, eye.z, 0}, u.camRight = {m.right.x, m.right.y, m.right.z, 0}, u.camUp = {m.up.x, m.up.y, m.up.z, 0}, u.hole[0] = m.holes[0];
        const std::vector<Vec4f> seen = test::ask(kLensSpv, u, cases);
        for (Vec4f& c : cases) c.w = 2;
        const std::vector<Vec4f> drawn = test::ask(kLensSpv, u, cases);
        for (size_t i = 0; i < looks.size(); ++i) {
            const Vec3f there{seen[i].x, seen[i].y, seen[i].z}, at = looks[i].at, name = m.seenAt(at);
            apart = std::max(apart, double(length(there - name) / length(name - eye)));
            const double off = here * length(normalize(there - eye) - looks[i].seen);  // in horizons, at the distance of the hole
            const bool close = looks[i].close;
            worst[close] = std::max(worst[close], off), sum[close] += off, ++many[close];
            if (here < 40 || length(looks[i].seen + out) > 0.25) continue;
            // A bit to the side it is seen as far from there as `drawn` says. That is kept within limits.
            const auto moved = [&](const Vec3f& by) { return length(m.seenAt(at + by * 0.1f) - name) / 0.1; };
            const double x = moved(m.right), y = moved(m.up), wide = std::hypot(x, y);
            if (wide < 0.5 || x > 5 || y > 5) continue;
            const double ratio = std::hypot(std::hypot(drawn[i].x, drawn[i].y), std::hypot(drawn[i].z, drawn[i].w)) / wide;
            least = std::min(least, ratio), most = std::max(most, ratio), ++drawnOut;
        }
    }
    std::printf("    in horizons: of %d places %.3f off on average, %.2f at most; close to the eye %.4f. Names are %.6f off the picture. %d are drawn out %.2f to %.2f times as far as they should\n",
                many[0], sum[0] / many[0], worst[0], worst[1], apart, drawnOut, least, most);
    CHECK(many[0] > 500 && many[1] > 30 && drawnOut > 100);
    CHECK_LT(sum[0] / many[0], 0.04);
    CHECK_LT(worst[0], 0.18);
    CHECK_LT(worst[1], 0.01);  // what the camera follows stays in the middle of the picture
    CHECK_LT(apart, 1e-4);
    CHECK(least > 0.8 && most < 1.25);
    CHECK_VALIDATION();
}

// Light that passes two holes was turned by one after the other, each at one point. So when they changed places in depth, twice in
// each round, all of the picture leapt aside. And the name of the one behind was shifted, that of the one in front was not.
TEST("space/two black holes do not leap aside when they change places in depth, and their names sit on them") {
    View v(2048, {{BodyType::Hole, 4.3e6f, 0.3f, {-100.0f, 0, 0}, {0, 40.0f, 0}}, {BodyType::Hole, 4.3e6f, 0.3f, {100.0f, 0, 0}, {0, -40.0f, 0}}, {BodyType::Star, 1.0f, 0.3f, {0, 0, 900.0f}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.snap(CameraSnap::Manual); });
    v.frames(20);
    const Vec3f one = toFloat(e.staging().bodies[0].pos), other = toFloat(e.staging().bodies[1].pos), middle = (one + other) * 0.5f;
    const Vec3f line = normalize(other - one), side = normalize(cross(line, {0, 0, 1}));
    std::vector<uint8_t> px[3];
    CameraMatrices m[3];
    for (int k = 0; k < 3; ++k) {  // the other one comes nearer, and is the nearer one in the last two pictures
        const float turn = 0.001f * (float(k) - 0.5f);
        lookAt(e, middle, 900, middle + side + line * turn);
        v.frames(3);
        px[k] = e.readPixels(), m[k] = e.camera().matrices();
    }
    const double leap = apart(px[0], px[1]), usual = apart(px[1], px[2]);
    float x1, y1, x2, y2, depth;
    CHECK(m[1].project(one, x1, y1, depth) && m[1].project(other, x2, y2, depth));
    // From a name to where the dark ends on both sides, a bit above the line of their way.
    const auto dark = [&](float x, float y, int by) {
        int n = 0;
        while (n < 200 && brightness(px[1], uint32_t(int(x) + n * by), uint32_t(y) - 15) < 60) ++n;
        return n;
    };
    const int out1 = dark(x1, y1, x1 < x2 ? -1 : 1), in1 = dark(x1, y1, x1 < x2 ? 1 : -1), out2 = dark(x2, y2, x1 < x2 ? 1 : -1), in2 = dark(x2, y2, x1 < x2 ? -1 : 1);
    std::printf("    the picture changes by %.2f when they change places, by %.2f in the step after it. Names at %.1f and %.1f of %u, the dark reaches %d and %d dots outward from there, %d and %d inward\n",
                leap, usual, x1, x2, kWide, out1, out2, in1, in2);
    CHECK(usual > 0.01);
    CHECK_LT(leap, 1.5 * usual);
    CHECK_LT(std::abs(x1 + x2 - float(kWide)), 0.5f);  // alike from both sides, as they are
    CHECK(out1 > 20 && std::abs(out1 - out2) <= 1 && std::abs(in1 - in2) <= 1 && std::abs(out1 - in1) <= 4);
    CHECK_VALIDATION();
}

// The dots of a planet go by where the light has been that comes in there, its name, its ring and its way by where the planet is. Beside
// one hole that is the same. Beside more of them the planet was outside of its own ring in one place of four.
TEST("space/a planet beside two and more black holes sits in its own ring, and no star is moved for that") {
    std::mt19937 dice(11);
    const auto any = [&](float most) { return most * (2.0f * float(dice() >> 8) / float(1 << 24) - 1.0f); };
    constexpr float kRing = 0.0053f;  // as an angle: 6 dp on the open Fold
    int places = 0, outside = 0, lost = 0;
    double sum = 0, worst = 0, rim = 0, star = 0;
    for (int round = 0; round < 48; ++round) {
        CameraMatrices m{};
        gpu::FrameUniforms u{};
        // The first one is seen from far away, behind both holes, with a planet that is moved by many times the way to its star.
        m.eye = round == 0 ? Vec3f{44, 0, 5000} : normalize(Vec3f{any(1), any(1), any(0.5f)}) * (850 + any(350));
        m.forward = normalize(m.eye) * -1.0f, m.right = normalize(cross(m.forward, {0, 0, 1})), m.up = cross(m.right, m.forward);
        for (int k = 0; k < 2 + round % 3; ++k)
            u.hole[k] = m.holes[size_t(k)] = {k == 0 ? -190.0f : k == 1 ? 190.0f : any(250), k < 2 ? 0 : k == 2 ? 260.0f : -260.0f, k < 2 ? 0 : any(60), k < 2 ? 18.25f : 13 + any(5)};
        u.camPos = {m.eye.x, m.eye.y, m.eye.z, 0}, u.camForward = {m.forward.x, m.forward.y, m.forward.z, 0};
        u.camRight = {m.right.x, m.right.y, m.right.z, 0}, u.camUp = {m.up.x, m.up.y, m.up.z, 0};
        std::vector<Vec4f> bodies;  // planets, then the holes and a star beside each planet, at a hundredth of its ring or far outside of it
        while (bodies.size() < MAX_POINTS) {
            const Vec3f at = round == 0 && bodies.empty() ? Vec3f{70, 10, -500} : Vec3f{any(600), any(600), any(200)};
            bool gone = false;
            m.seenAt(at, &gone);
            for (const Vec4f& h : m.holes) gone |= length(at - Vec3f{h.x, h.y, h.z}) < 2 * h.w;
            if (gone || length(at - m.eye) < 250) continue;
            u.globe[bodies.size()] = {at.x, at.y, at.z, 1}, u.globeLong[bodies.size()] = {1, 0, 0, 1};
            bodies.push_back({at.x, at.y, at.z, 1});
        }
        for (const Vec4f& h : m.holes)
            if (h.w > 0) bodies.push_back({h.x, h.y, h.z, 0});
        for (size_t k = 0; k < MAX_POINTS; ++k) {
            const Vec3f by = round == 0 && k == 0 ? Vec3f{2, 0, 0} : normalize(Vec3f{any(1), any(1), any(1)}) * (0.05f * std::pow(1500.0f, 0.5f + any(0.5f)));
            bodies.push_back({bodies[k].x + by.x, bodies[k].y + by.y, bodies[k].z + by.z, 0});
        }
        const CameraMatrices before = m;
        m.sitOn(bodies);
        for (size_t k = MAX_POINTS; k < bodies.size(); ++k) {
            const Vec3f at{bodies[k].x, bodies[k].y, bodies[k].z};
            star = std::max(star, double(length(m.seenAt(at) - before.seenAt(at)) / length(at - m.eye)));
        }
        std::vector<Vec4f> cases;
        for (size_t k = 0; k < MAX_POINTS; ++k) {
            const Vec3f look = normalize(m.seenAt({bodies[k].x, bodies[k].y, bodies[k].z}) - m.eye);
            cases.push_back({look.x, look.y, look.z, float(3 + k)});
        }
        const std::vector<Vec4f> miss = test::ask(kLensSpv, u, cases);
        for (size_t k = 0; k < MAX_POINTS; ++k) {
            const Vec3f p{bodies[k].x, bodies[k].y, bodies[k].z}, moved = m.seenAt(p) - before.seenAt(p);
            const float away = length(p - m.eye);
            const double off = double(length(Vec3f{miss[k].x, miss[k].y, miss[k].z})) / away;
            ++places;
            if (length(moved) == 0 && off > 2e-4) {
                ++lost;  // it is seen far from there, or nowhere
                continue;
            }
            outside += length(moved) > kRing * away;
            sum += off, worst = std::max(worst, off);
            const Vec3f edge = p + m.up * (kRing * away);  // its ring goes along
            rim = std::max(rim, double(length(m.seenAt(edge, nullptr, p) - before.seenAt(edge) - moved)) / away);
        }
    }
    std::printf("    %d places: without that %d planets would be outside of their rings. Now their middles are %.5f off the picture on average, %.5f at most (the ring reaches %.4f), its rim %.5f. %d not found, stars and holes move by %.6f\n",
                places, outside, sum / (places - lost), worst, double(kRing), rim, lost, star);
    CHECK(outside > places / 5);
    CHECK_LT(worst, 2e-4);
    CHECK_LT(rim, 1e-6);
    CHECK_LT(star, 1e-6);
    CHECK(lost < places / 50);
    // A star in the very middle of one leaves no room to move it, and no broken number either.
    CameraMatrices m{};
    m.eye = {0, 0, 900}, m.right = {1, 0, 0}, m.up = {0, 1, 0}, m.holes[0] = {-190, 0, 0, 18.25f}, m.holes[1] = {190, 0, 0, 18.25f};
    const Vec3f p{30, 200, -100}, there = m.seenAt(p);
    m.sitOn(std::vector<Vec4f>{{p.x, p.y, p.z, 1}, {p.x, p.y, p.z, 0}});
    CHECK_LT(length(m.seenAt(p) - there), 1e-3f);
    CHECK_VALIDATION();
}

// Whoever follows a planet or a star that a giant hole has caught is that close to the hole, and sees all of this around the eye.
TEST("space/right beside a black hole its haze and its disc go on all around the eye") {
    // The star falls in at once, from a side, so that the disc is tilted by 45 degrees.
    View v(2048, {{BodyType::Hole, 4.3e6f}, {BodyType::Star, 1.0f, 0.3f, {80.0f, 0, 0}, {-150.0f, 40.0f, 40.0f}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(20);
    e.post([](Engine& g) { g.snap(CameraSnap::Manual); g.start(); });
    for (int i = 0; i < 400 && (e.mode() == RunMode::Staged || e.scene().holes.empty()); ++i) v.frames(1);
    CHECK(!e.scene().holes.empty());
    if (e.scene().holes.empty()) return;
    // How much brighter, of red, the picture is on one side of the line where the hole is right beside the eye. Up and down through
    // the middle, seen from so many horizons beside the hole.
    const auto step = [&](float away, const Vec3f& way, double& light) {
        const SceneHole& h = e.scene().holes[0];
        const Vec3f eye = h.pos + Vec3f{0, -away * h.horizon, 0};
        lookAt(e, eye + way * 2.0f, 2, eye);
        v.frames(3);
        const std::vector<uint8_t> px = e.readPixels();
        double sides[2] = {};
        for (uint32_t y = 0; y < kHigh; ++y)
            for (uint32_t k = 2; k < 6; ++k) sides[0] += px[4 * (size_t(y) * kWide + kWide / 2 - 1 - k)], sides[1] += px[4 * (size_t(y) * kWide + kWide / 2 + k)];
        light = (sides[0] + sides[1]) / (8.0 * kHigh);
        return std::abs(sides[0] - sides[1]) / (4.0 * kHigh);
    };
    double light = 0;
    const double haze = step(2.7f, {-1, 0, 0}, light);
    std::printf("    before it glows: light of %.1f beside the eye, %.2f more on one side\n", light, haze);
    CHECK(light > 15);
    CHECK_LT(haze, 0.1 * light);
    for (int i = 0; i < 1200 && e.scene().holes[0].disc.end < 13; ++i) v.frames(1);
    e.post([](Engine& g) { g.pause(); });
    v.frames(10);
    const Disc glowing = e.scene().holes[0].disc;
    const double disc = step(6.0f, {0.5f, 0, -0.866f}, light);
    std::printf("    its disc glows with %.2f and reaches out to %.1f: light of %.1f beside the eye, %.2f more on one side\n", glowing.glow, glowing.end, light, disc);
    CHECK(light > 30);
    CHECK_LT(disc, 0.4 * light);
    // Whoever falls in sees nothing any more, whichever way, and right in the middle too, where the hole is in no direction at all.
    // Out again it is all there as before.
    for (const float away : {0.95f, 0.4f, 1e-6f, 0.0f, -1e-6f, -0.4f})
        for (const double yaw : {0.0, 0.5 * kPi}) {
            const SceneHole& h = e.scene().holes[0];
            const Vec3d back{std::cos(yaw), std::sin(yaw), 0};
            const_cast<Camera&>(e.camera()).jumpTo({toDouble(h.pos) + Vec3d{0, 0, away * h.horizon} - back * 2.0, 2, yaw, 0});
            v.frames(2);
            const std::vector<uint8_t> px = e.readPixels();
            size_t lit = 0;
            for (size_t i = 0; i < px.size(); i += 4) lit += px[i] + px[i + 1] + px[i + 2] > 6;
            if (lit) std::printf("    %g horizons from its middle %zu dots are lit\n", away, lit);
            CHECK(lit == 0);
        }
    double again = 0;
    step(6.0f, {0.5f, 0, -0.866f}, again);
    CHECK_LT(std::abs(again - light), 0.02 * light);
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/a star beside or behind the eye lights up the sky on its own side alone") {
    View v(4096, {{BodyType::Star, 1.0f}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.snap(CameraSnap::Manual); });
    v.frames(60);
    const float radius = float(e.staging().bodies[0].radius);
    // The eye rests so many radii away and turns: seen from there the star is so many degrees away from the middle of the picture.
    const auto look = [&](float away, double from) {
        const Vec3f eye = Vec3f{0, away * radius, 0};
        lookAt(e, eye + Vec3f{float(std::sin(from * kPi / 180)), -float(std::cos(from * kPi / 180)), 0} * 2.0f, 2, eye);
        for (int i = 0; i < 4; ++i) e.frame(v.now);  // no time goes by, or the star boils on
        return e.readPixels();
    };
    // Right behind the eye nothing of it is seen: there is only the sky, which is the same from far away.
    for (const float away : {10.0f, 3.0f, 1.2f}) {
        const std::vector<uint8_t> near = look(away, 180), far = look(2000, 180);
        int other = 0;
        for (uint32_t y = 0; y < kHigh; ++y)
            for (uint32_t x = 0; x < kWide; ++x) other += std::abs(brightness(near, x, y) - brightness(far, x, y)) > 6;
        std::printf("    %g radii behind the eye it changes %d dots of the sky\n", away, other);
        CHECK(other == 0);
    }
    // Which way one looks changes nothing of what comes from one side of the sky, also where the star goes by beside the eye.
    double most = 0, light = 0;
    for (double from = 45; from < 120; from += 15) {
        double sums[2][6] = {};
        for (const int turned : {0, 1}) {
            const std::vector<uint8_t> px = look(1.5f, from + 15 * turned);
            const CameraMatrices m = e.camera().matrices();
            for (int k = 0; k < 6; ++k) {  // places that both show
                const double at = (from + 7.5 + 2 * (k - 2.5)) * kPi / 180;
                float x, y, depth;
                CHECK(m.project(m.eye + Vec3f{float(std::sin(at)), -float(std::cos(at)), 0} * 1000.0f, x, y, depth) && x > 16 && x < kWide - 16);
                for (int i = 0; i < 24 * 24; ++i) sums[turned][k] += brightness(px, uint32_t(x) - 12 + i % 24, uint32_t(y) - 12 + i / 24) / (3.0 * 24 * 24);
            }
        }
        for (int k = 0; k < 6; ++k) most = std::max(most, std::abs(sums[0][k] - sums[1][k])), light = std::max(light, sums[0][k]);
    }
    std::printf("    two pictures of the same place differ by %.1f of 255 at most, with light of up to %.0f\n", most, light);
    CHECK(light > 30);
    CHECK_LT(most, 4);
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/a planet behind the eye hides no line") {
    View v(2048, {{BodyType::Star, 1.0f}, {BodyType::Planet, 1.0f, 0.3f, {6.0f, 0, 0}}, {BodyType::Planet, 1.0f, 0.3f, {6.0f, 8.0f, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) {
        g.setOverlays(OVERLAY_TRAILS);
        g.snap(CameraSnap::Manual);
    });
    v.frames(60);
    const Vec3f near = toFloat(e.staging().bodies[1].pos), far = toFloat(e.staging().bodies[2].pos);
    const float radius = float(e.staging().bodies[1].radius);
    int lit[2] = {};
    for (const int beside : {0, 1}) {  // right in front of the near one or beside it, one looks at the way ahead of the far one
        const Vec3f eye = near + Vec3f{60.0f * float(beside), 5, 0} * radius;
        lookAt(e, far, length(eye - far), eye);
        v.frames(6);
        const std::vector<uint8_t> px = e.readPixels();
        for (uint32_t x = kWide / 2 - 80; x < kWide / 2 - 10; ++x) lit[beside] += std::min(brightness(px, x, kHigh / 2 - 1), brightness(px, x, kHigh / 2)) > 360;
    }
    std::printf("    its dashes light up %d dots with a planet right behind the eye, %d with it beside\n", lit[0], lit[1]);
    CHECK(lit[1] > 15 && std::abs(lit[0] - lit[1]) < 8);
    CHECK(e.device().validationErrors() == 0);
}

// White on a yellow star or violet on a blue one, a ring is hard to see without. In the glow of a star the edge would be seen itself.
TEST("space/the ring of a planet has a dark edge before a star, and the line from a star to its name has none") {
    View v(2048, {{BodyType::Star, 1.0f}, {BodyType::Planet, 1.0f, 0.3f, {12.0f, 0, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.snap(CameraSnap::Manual); });
    v.frames(60);
    const Vec3f star = toFloat(e.staging().bodies[0].pos), planet = toFloat(e.staging().bodies[1].pos);
    const float radius = float(e.staging().bodies[0].radius);
    int lighter[2] = {}, darker[2] = {};
    for (const int beside : {0, 1}) {  // the planet before the middle of that star, then far out of the picture
        if (beside) lookAt(e, star, 14, star + Vec3f{0, 14, 0});
        else lookAt(e, star, 30, planet);
        std::vector<uint8_t> px[2];
        for (const uint32_t shown : {0u, OVERLAY_LABELS}) {
            e.post([shown](Engine& g) { g.setOverlays(shown); });
            for (int i = 0; i < 6; ++i) e.frame(v.now);  // no time goes by, or the star boils on
            px[shown != 0] = e.readPixels();
        }
        const CameraMatrices m = e.camera().matrices();
        float x, y, depth;
        CHECK(m.project(beside ? star : planet, x, y, depth));
        const float rim = beside ? radius / m.pixelSize(depth) : 0;
        for (uint32_t row = 0; row < kHigh; ++row)
            for (uint32_t column = 0; column < kWide; ++column) {
                const float away = std::hypot(float(column) + 0.5f - x, float(row) + 0.5f - y) - rim;
                if (away < (beside ? 2.0f : 0.0f) || away > 12) continue;
                const int more = brightness(px[1], column, row) - brightness(px[0], column, row);
                lighter[beside] += more > 60, darker[beside] += more < -30;
            }
    }
    std::printf("    around a planet before its star %d dots turn lighter and %d darker, at the rim of a star %d and %d\n", lighter[0], darker[0], lighter[1], darker[1]);
    CHECK(lighter[0] > 10 && darker[0] > 60);
    CHECK(lighter[1] > 5 && darker[1] == 0);
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/the way ahead of a planet leads up to it, however closely one looks") {
    View v(2048, {{BodyType::Star, 1.0f}, {BodyType::Planet, 1.0f, 0.3f, {6.0f, 0, 0}, {0, 0.2064f, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.setOverlays(OVERLAY_TRAILS); });
    v.frames(20);
    const Vec3f planet = toFloat(e.staging().bodies[1].pos);
    const float radius = float(e.staging().bodies[1].radius);
    e.post([&](Engine& g) { g.track(g.staging().bodies[1].id); });  // only then the camera may get so near
    v.frames(60);
    for (const float away : {12.0f, 5.0f, 4.0f}) {
        lookAt(e, planet, away * radius, planet + Vec3f{1, 0, 0.2f});
        v.frames(6);
        const std::vector<uint8_t> px = e.readPixels();
        int lit = 0;
        for (int k = 0; k < 40; ++k) {  // up to the edge of the picture
            float x, y, depth;
            CHECK(e.camera().matrices().project(planet + Vec3f{0, radius * std::lerp(1.2f, 0.38f * away, float(k) / 40), 0}, x, y, depth));
            int most = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) most = std::max(most, brightness(px, uint32_t(int(x) + dx), uint32_t(int(y) + dy)));
            lit += most > 420;
        }
        std::printf("    from %.0f of its radii: %d of 40 places beside it are lit\n", away, lit);
        CHECK(lit > 8);
    }
    CHECK(e.device().validationErrors() == 0);
}

// The grid of the planets ends 50 units out: a little plate before the shadow of a giant hole.
TEST("space/the grid of a wide scene is seen all around its black hole, and not before the shadow") {
    View v(2048, {{BodyType::Hole, 4.3e6f}, {BodyType::Star, 5, 0.3f, {280, 0, 0}, {0, 60, 0}}, {BodyType::Star, 5, 0.3f, {-280, 0, 0}, {0, -60, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(60);
    lookAt(e, {}, 2600, {0.4f, -0.8f, 0.6f});
    const std::vector<uint8_t> without = v.rested();
    e.post([](Engine& g) { g.setOverlays(OVERLAY_GRID | OVERLAY_ROCHE); });
    v.frames(30);
    const std::vector<uint8_t> with = v.rested();
    const CameraMatrices m = e.camera().matrices();
    float x, y, depth;
    CHECK(m.project({}, x, y, depth));
    const float shadow = 2.598f * e.scene().holes.at(0).horizon / m.pixelSize(depth);
    int on = 0, off = 0;
    for (uint32_t row = 0; row < kHigh; ++row)
        for (uint32_t column = 0; column < kWide; ++column) {
            const float r = std::hypot(column + 0.5f - x, row + 0.5f - y) / shadow;
            const bool lit = brightness(with, column, row) > brightness(without, column, row) + 24;
            on += lit && r < 0.4f;
            off += lit && r > 2;
        }
    std::printf("    a shadow of %.0f dots: %d dots of lines in the middle of it, %d around it\n", shadow, on, off);
    CHECK(shadow > 8);
    CHECK(on == 0);
    CHECK(off > 1500);
    CHECK(e.device().validationErrors() == 0);
}

// All on one line: two planets, a red star, and a large planet behind it. Another star lies beside that line, between the first two.
// From so far away the planets are points of light, or dark ones before a star, and at their rims one half sees what is behind.
TEST("space/a planet behind a star is not seen, not even at the rim of others before it") {
    std::vector<uint8_t> px[2][3];
    for (const int there : {0, 1}) {
        View v(4096, {{BodyType::Star, 0.3f}, {BodyType::Planet, 1.0f, 0.3f, {6.0f, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {4.5f, 5.0f, 0}},
                      {BodyType::Planet, 1.0f, 0.3f, {3.0f, 0, 0}}, {BodyType::Planet, 300.0f, 0.3f, {-6.0f, there ? 0.0f : 60.0f, 0}}}, 1);
        if (!v.ok) return;
        Engine& e = v.engine;
        v.frames(20);
        e.post([](Engine& g) { g.snap(CameraSnap::Manual); g.start(); });  // there are no lines around bodies then
        for (int i = 0; i < 400 && e.mode() == RunMode::Staged; ++i) v.frames(1);
        e.post([](Engine& g) { g.pause(); });
        v.frames(10);
        const SceneBody* body = e.scene().find(e.staging().bodies[1].id);
        CHECK(body);
        if (!body) return;
        for (const int k : {0, 1, 2}) {
            lookAt(e, body->pos, 14, body->pos + Vec3f{14, 0.02f * float(k - 1), 0.02f * float(k - 1)});
            v.frames(3);
            px[there][k] = e.readPixels();
        }
        CHECK(e.device().validationErrors() == 0);
    }
    int differ = 0, dark = 0;
    for (const int k : {0, 1, 2})
        for (uint32_t y = kHigh / 2 - 8; y < kHigh / 2 + 8; ++y)
            for (uint32_t x = kWide / 2 - 8; x < kWide / 2 + 8; ++x) {
                const int a = brightness(px[0][k], x, y), b = brightness(px[1][k], x, y);
                differ += std::abs(a - b) > 24;
                dark += a < 60;
            }
    std::printf("    %d dots are dark where the first two pass before the star, %d differ with a planet behind it\n", dark, differ);
    CHECK(dark > 15);
    CHECK(differ == 0);
}

// It goes the whole way with it, up to where nothing of it is left, and then shows what has it.
TEST("space/the camera goes right up to a planet, stays with it and goes on with the black hole that has it") {
    View v(2048, {{BodyType::Hole, 1e6f}, {BodyType::Star, 1.0f, 0.3f, {0, 400.0f, 0}}, {BodyType::Planet, 1.0f, 0.3f, {60.0f, 0, 0}, {-150.0f, 4.0f, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(40);
    const Vec3f planet = toFloat(e.staging().bodies[2].pos), star = toFloat(e.staging().bodies[1].pos);
    const auto offMiddle = [&](const Vec3f& at) {  // in widths of the picture
        float x, y, depth;
        return e.camera().matrices().project(at, x, y, depth) ? std::hypot(x - kWide * 0.5f, y - kHigh * 0.5f) / kWide : 1e9f;
    };
    const double afar = e.camera().pose().distance;
    e.post([&](Engine& g) { g.track(g.staging().bodies[2].id); });
    v.frames(1);
    int way = 1;
    float most = offMiddle(planet);
    const float first = most;
    for (; way < 100 && !e.camera().settled(); ++way) v.frames(1), most = std::max(most, offMiddle(planet));
    const double near = e.camera().pose().distance / e.staging().bodies[2].radius;
    const float day = dot(normalize(e.camera().matrices().eye - planet), normalize(star - planet));
    std::printf("    from %.0f Sun radii away to %.1f radii of the planet in %d pictures, it is %.2f of a width off the middle at most, %.2f before\n", afar, near, way, most, first);
    CHECK(near > 3 && near < 15 && way > 10 && way < 70);
    CHECK(most < first + 0.05f);
    CHECK(day > 0.3f);  // on its day side

    e.post([](Engine& g) { g.start(); });
    float off = 0;
    int gone = 0;
    double before = 0, leap = 0;
    for (int i = 0; i < 1500 && gone < 60; ++i) {
        const double was = e.camera().pose().distance;
        v.frames(1);
        const SceneBody* b = e.scene().find(e.staging().bodies[2].id);
        if (b && e.mode() == RunMode::Running) off = std::max(off, offMiddle(b->pos)), before = e.camera().pose().distance;
        if (!b) ++gone, leap = std::max(leap, e.camera().pose().distance / was);
    }
    std::printf("    with it %.3f of a width off the middle at most; %d pictures after its end from %.2f to %.0f Sun radii away, by a factor of %.2f at most in one\n", off, gone,
                before, e.camera().pose().distance, leap);
    CHECK(off < 0.02f);
    CHECK(gone == 60 && before < 1 && e.camera().pose().distance > 50 && leap < 2);
    CHECK(offMiddle(e.scene().holes[0].pos) < 0.5f);
    CHECK(e.published().camera == CameraSnap::Track && e.published().trackedId == e.staging().bodies[0].id);
    CHECK(e.device().validationErrors() == 0);
}

// Else it would be left behind in an empty sky.
TEST("space/the camera goes on with whatever has the star that it followed, a black hole or another star") {
    for (const bool hole : {true, false}) {
        const std::vector<PlacedBody> bodies = hole ? std::vector<PlacedBody>{{BodyType::Hole, 4.3e6f}, {BodyType::Star, 1.0f, 0.3f, {80.0f, 0, 0}, {-150.0f, 40.0f, 40.0f}}}
                                                    : std::vector<PlacedBody>{{BodyType::Star, 1.0f}, {BodyType::Star, 0.5f, 0.3f, {2.2f, 0, 0}, {-0.6f, 0.05f, 0}}};
        View v(2048, bodies, 1);
        if (!v.ok) return;
        Engine& e = v.engine;
        v.frames(40);
        const uint32_t other = e.staging().bodies[0].id, star = e.staging().bodies[1].id;
        e.post([=](Engine& g) { g.track(star), g.start(); });
        int with = 0, i = 0;
        for (; i < 1500 && (e.mode() == RunMode::Staged || e.scene().find(star)); ++i) v.frames(1), with += e.published().trackedId == star;
        v.frames(80);
        const SceneBody* b = e.scene().find(other);
        CHECK(b != nullptr);
        if (!b) return;
        float x, y, depth;
        const bool seen = e.camera().matrices().project(b->pos, x, y, depth);
        const double off = seen ? std::hypot(x - kWide * 0.5f, y - kHigh * 0.5f) / kWide : 9, large = b->radius / e.camera().pose().distance;
        std::printf("    followed for %d pictures, then with body %u: %.3f of a width off the middle, radius %.3f of the distance\n", with, e.published().trackedId, off, large);
        CHECK(with > 1 && i < 1500);
        CHECK(e.published().camera == CameraSnap::Track && e.published().trackedId == other);
        CHECK(off < 0.05 && large > 0.05 && large < 0.4);
        CHECK(e.device().validationErrors() == 0);
    }
}

// One scene can be a hundred times as wide as another: from where the camera was left a star may be a dot, or behind the eye.
TEST("space/a scene that is picked or opened is seen whole once, wherever the camera was left, and no slider moves it") {
    const auto with = [](std::vector<PlacedBody> bodies) {
        ImpactParams p;
        p.particleCount = 2048;
        p.bodies = std::move(bodies);
        return p;
    };
    const ImpactParams planets = with({}), wide = with({{BodyType::Hole, 1e5f}, {BodyType::Star, 1.0f, 0.3f, {92.83f, 0, 0}, {-1.375f, 7.649f, 0}}}),
                       close = with({{BodyType::Star, 1.0f}, {BodyType::Star, 1.0f, 0.3f, {3.386f, 0, 0}, {-0.05532f, 0.2744f, 0}}});
    View v(2048, {}, 0.28f);
    if (!v.ok) return;
    Engine& e = v.engine;
    const auto set = [&](const ImpactParams& p, bool picked) {
        e.post([=](Engine& g) { g.setParams(p, picked); });
        v.frames(60);
    };
    const auto snap = [&](CameraSnap s) {
        e.post([=](Engine& g) { g.snap(s); });
        v.frames(80);
    };
    const auto same = [](const CameraPose& a, const CameraPose& b, double off) {
        return length(a.target - b.target) <= off * b.distance && std::abs(a.distance / b.distance - 1) <= off && std::abs(a.yaw - b.yaw) <= off &&
               std::abs(a.pitch - b.pitch) <= off;
    };
    // Whether it is right where the button for this view would bring it, or on Manual where Auto would from the same side.
    const auto whole = [&](const char* what, CameraSnap view) {
        const CameraPose is = e.camera().pose();
        const bool kept = e.published().camera == view;
        snap(view == CameraSnap::Manual ? CameraSnap::Auto : view);
        const CameraPose best = e.camera().pose();
        std::printf("    %s: %.2f away, the button for that %.2f\n", what, is.distance, best.distance);
        snap(view);
        return kept && same(is, best, 0.01);
    };
    v.frames(60);
    const auto turn = [&] {
        e.post([](Engine& g) {
            g.touchDown(100, 100);
            g.touchMove(130, 90);
            g.touchUp(0, 0);
        });
        v.frames(20);
    };
    turn();
    set(wide, true);
    CHECK(whole("Manual, a star far from a black hole", CameraSnap::Manual));
    set(close, true);
    CHECK(whole("Manual, two Suns close together", CameraSnap::Manual));
    set(planets, true);
    CHECK(whole("Manual, two planets", CameraSnap::Manual));

    // What somebody has placed stays there for the next crash of planets, which is as large, and for all that the sliders do.
    e.post([](Engine& g) { g.pinch(1.7f, 0, 0); });
    v.frames(60);
    CameraPose mine = e.camera().pose();
    ImpactParams other = planets;
    other.velocity = 1.4f;
    set(other, true);
    CHECK(same(e.camera().pose(), mine, 1e-6));
    set(close, true);
    e.post([](Engine& g) { g.pinch(1.7f, 0, 0); });
    v.frames(60);
    mine = e.camera().pose();
    other = close;
    other.bodies[1].vel.y = 0.31f;
    set(other, false);
    CHECK(same(e.camera().pose(), mine, 1e-6));

    // The other views go along, and one that was with something of the scene before shows all of the new one.
    for (const CameraSnap view : {CameraSnap::Impact, CameraSnap::Disk}) {
        set(planets, true);
        snap(view);
        set(wide, true);
        CHECK(whole(view == CameraSnap::Impact ? "Impact" : "Disk", view));
    }
    for (const CameraSnap view : {CameraSnap::Track, CameraSnap::Ground}) {
        set(planets, true);
        snap(view);
        CHECK(e.published().camera == view);
        set(wide, true);
        CHECK(whole(view == CameraSnap::Track ? "with Theia" : "from the ground", CameraSnap::Auto));
    }

    // The next start is seen whole as well where fingers have moved the camera during the run, else from as near as the last one.
    const auto start = [&] {
        e.post([](Engine& g) { g.start(); });
        for (int i = 0; i < 1000 && units::hours(e.recorder().endTime()) < 0.1; ++i) v.frames(1);
    };
    const auto closer = [&] {
        e.post([](Engine& g) { g.pinch(4, 0, 0); });
        v.frames(60);
    };
    const auto again = [&] {
        e.post([](Engine& g) { g.pause(), g.reset(); });
        v.frames(60);
        CHECK(e.mode() == RunMode::Staged && e.published().camera == CameraSnap::Manual);
    };
    set(close, true);
    start();
    closer();
    again();
    CHECK(whole("Manual, after a run one has gone closer to", CameraSnap::Manual));
    closer();
    mine = e.camera().pose();
    start();
    again();
    CHECK(same(e.camera().pose(), mine, 1e-6));
    start();
    turn();
    again();
    CHECK(whole("Manual, started from close by and turned since", CameraSnap::Manual));

    SavedRun run;
    set(close, true);
    start();
    e.post([&](Engine& g) { g.pause(), run = g.capture(), g.reset(); });
    v.frames(1);
    set(wide, true);
    snap(CameraSnap::Manual);
    e.post([&](Engine& g) { g.open(run); });
    v.frames(20);
    CHECK(e.mode() == RunMode::Paused && whole("Manual, a run out of a file", CameraSnap::Manual));
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/the surface of a star is as fine with few particles as with many") {
    double fine[2] = {};  // how much one dot differs from the next
    for (const int many : {0, 1}) {
        View v(many ? 32768 : 2048, {{BodyType::Star, 1.0f}}, 1);
        if (!v.ok) return;
        Engine& e = v.engine;
        e.post([](Engine& g) { g.snap(CameraSnap::Top); });
        v.frames(120);
        const CameraPose pose = e.camera().pose();
        e.post([](Engine& g) { g.snap(CameraSnap::Manual); });
        v.frames(1);
        const_cast<Camera&>(e.camera()).jumpTo({{}, 4.0, pose.yaw, pose.pitch});
        v.frames(20);
        const std::vector<uint8_t> px = e.readPixels();
        const CameraMatrices m = e.camera().matrices();
        float mx, my, depth;
        m.project({}, mx, my, depth);
        int dots = 0;
        for (uint32_t y = 0; y < kHigh; ++y)
            for (uint32_t x = 0; x < kWide; ++x) {
                if (std::hypot(float(x) - mx, float(y) - my) * m.pixelSize(depth) > 0.5f) continue;
                ++dots;
                fine[many] += (std::abs(brightness(px, x + 1, y) - brightness(px, x, y)) + std::abs(brightness(px, x, y + 1) - brightness(px, x, y))) / 6.0;
            }
        fine[many] /= dots;
        std::printf("    %d particles: one dot differs from the next by %.2f of 255\n", many ? 32768 : 2048, fine[many]);
        CHECK(e.device().validationErrors() == 0);
    }
    CHECK(fine[0] > 0.92 * fine[1]);
}

TEST("space/stirred gas shows wisps and no static, however many particles lie over each other") {
    // How large the swirls are must not differ from one block of 2 x 2 dots to the next, or the steps between those blocks are
    // larger than the ones inside of them.
    View v(12288, {{BodyType::Star, 1.0f, 0.3f, {-1.0f, 0, 0}, {0.9f, 0.2f, 0}}, {BodyType::Star, 1.0f, 0.3f, {1.0f, 0, 0}, {-0.9f, -0.2f, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.start(); });
    for (int i = 0; i < 4000 && e.frameClock().hours < 0.31; ++i) v.frames(1);
    e.post([](Engine& g) { g.pause(); });
    v.frames(3);
    const std::vector<uint8_t> px = e.readPixels();
    double steps[2] = {};  // inside of the blocks, and from one to the next
    for (uint32_t y = kHigh / 4; y < 3 * kHigh / 4; ++y)
        for (uint32_t x = kWide / 4; x < 3 * kWide / 4; ++x) {
            steps[x & 1] += std::abs(brightness(px, x + 1, y) - brightness(px, x, y));
            steps[y & 1] += std::abs(brightness(px, x, y + 1) - brightness(px, x, y));
        }
    std::printf("    at %.3f h the steps from one block of 2 x 2 dots to the next are %.3f times as large as those inside of them\n",
                e.frameClock().hours, steps[1] / steps[0]);
    CHECK(e.frameClock().hours >= 0.31);
    CHECK_LT(steps[1], 1.05 * steps[0]);
    CHECK(e.device().validationErrors() == 0);
}

// Gas is mist that hides mist: up close hundreds of its clouds lie over each other in every dot. What is wide there is worked out in a
// picture with far fewer dots, and must look as if it were not. As on a phone that is busy, the gas has fewer dots than its colors.
TEST("space/gas looks the same whether or not each of its clouds is worked out at every dot") {
    View v(8192, {{BodyType::Star, 1.0f, 0.3f, {-1.0f, 0, 0}, {0.9f, 0.2f, 0}}, {BodyType::Star, 1.0f, 0.3f, {1.0f, 0, 0}, {-0.9f, -0.2f, 0}}}, 0.68f, 0.36f);
    if (!v.ok) return;
    Engine& e = v.engine;
    const auto until = [&](double hours) {
        e.post([](Engine& g) { g.mode() == RunMode::Staged ? g.start() : g.resume(); });
        for (int i = 0; i < 4000 && e.frameClock().hours < hours; ++i) v.frames(1);
        e.post([](Engine& g) {
            g.pause();
            g.pinch(1, 0, 0);  // a camera held by hand
        });
        v.frames(3);
        e.waitForAnalysis();
        CHECK(e.frameClock().hours >= hours);
    };
    const auto look = [&](const char* what, double away, double yaw, double pitch, bool cut, Gap most, bool larger = true) {
        const_cast<Camera&>(e.camera()).setLeast(0.05);
        const_cast<Camera&>(e.camera()).jumpTo({toDouble(e.scene().middle), away, yaw, pitch});
        std::vector<uint8_t> px[2];
        for (const bool plain : {false, true}) {
            e.post([=](Engine& g) {
                g.setCutOpen(cut);
                g.setOverlays(plain ? LOOK_PLAIN : 0);
            });
            v.frames(4);
            px[plain] = e.readPixels();
        }
        const Gap gap = between(px[0], px[1]);
        std::printf("    %-22s %.2f of 255 apart on average, a square by %.1f at most, %.3f %% of all dots by more than 16\n", what, gap.mean, gap.square, 100 * gap.dots);
        if (larger) CHECK(gap.mean > 0);  // else both are the same way
        CHECK(gap.mean < most.mean);
        CHECK(gap.square < most.square);
        CHECK(gap.dots < most.dots);
    };
    constexpr Gap kStars{0.5, 9, 0.001}, kStirred{3.5, 36, 0.05};  // threads of stirred gas are dark and bright side by side
    until(0.01);
    look("one before the other", 2.6, 0.7, 0.2, false, kStars);
    look("cut open", 4, 0.5, 0.6, true, kStars);
    until(0.31);
    // One side of each is stirred up, the other still calm. Were one of them drawn in larger dots and the other not, they would meet in a ragged edge.
    look("they have struck", 8, 0.5, 0.3, false, kStars, false);
    look("from close by", 2, 0.5, 0.3, false, kStirred);
    look("from inside", 0.6, 0.5, 0.3, false, kStirred);
    look("cut open", 3, 0.5, 0.6, true, kStirred);
    until(0.42);
    look("they are one cloud", 8, 0.5, 0.3, false, kStirred);
    CHECK(e.device().validationErrors() == 0);
}

uint32_t half(float v) {
    int e;
    const float m = std::frexp(v, &e);
    return uint32_t(e + 14) << 10 | uint32_t(m * 2048 - 1024);
}

// Where one of a recorded moment is, see sim_snapshot.comp.
void put(uint32_t* w, const Vec3f& p) {
    const auto at = [](float x) { return uint32_t(std::lround((std::asinh(x / POS_COMPAND_A) / POS_COMPAND_K(256.0f) * 0.5f + 0.5f) * 2097151.0f)); };
    const uint32_t x = at(p.x), y = at(p.y), z = at(p.z);
    w[0] = x | y << 21;
    w[1] = y >> 11 | z << 10;
}

// All of one: at rest, with its outside toward +x.
void place(uint32_t* w, const Vec3f& p, float size, float mass, float heat) {
    put(w, p);
    w[2] = 0;
    w[3] = half(heat) << 16;
    w[4] = half(256.0f * mass * std::pow(float(kSmoothing) / size, 3.0f));
    w[5] = 255u | 128u << 8 | 255u << 16;
}

// The first moments of a scene that waits for its start.
SavedRun begun(View& v) {
    Engine& e = v.engine;
    e.post([](Engine& g) { g.start(); });
    for (int i = 0; i < 400 && e.recorder().size() < 3; ++i) v.frames(1);
    e.post([](Engine& g) { g.pause(); });
    v.frames(3);
    e.waitForAnalysis();
    SavedRun run;
    e.post([&](Engine& g) { run = g.capture(); });
    v.frames(1);
    CHECK(run.moments.size() >= 3);
    return run;
}

// The same run, but each particle lies where `lay` puts it: that gets its number and its words.
SavedRun laid(SavedRun run, const std::function<void(uint32_t, uint32_t*)>& lay) {
    const uint32_t count = run.params.particleCount;
    for (Snapshot& m : run.moments) {
        std::shared_ptr<uint32_t[]> words(new uint32_t[count * SNAPSHOT_WORDS]);
        std::copy_n(m.words.get(), count * SNAPSHOT_WORDS, words.get());
        for (uint32_t i = 0; i < count; ++i) lay(i, &words[i * SNAPSHOT_WORDS]);
        m.words = std::move(words);
    }
    return run;
}
// `more` times as dense, and that much hotter.
void pack(uint32_t* w, float more, float hotter = 1) {
    w[4] = (w[4] & 0xFFFF0000u) | half(halfToFloat(w[4] & 0xFFFFu) * more);
    w[3] = (w[3] & 0xFFFFu) | half(halfToFloat(w[3] >> 16) * hotter) << 16;
}

// What a run looks like from there: as a phone draws it, and with each cloud of gas worked out at every dot.
std::array<std::vector<uint8_t>, 2> bothWays(View& v, const SavedRun& run, const CameraPose& from) {
    Engine& e = v.engine;
    e.post([&](Engine& g) { g.open(run); });
    v.frames(3);
    e.post([](Engine& g) { g.pinch(1, 0, 0); });  // a camera held by hand
    v.frames(1);
    const_cast<Camera&>(e.camera()).jumpTo(from);
    std::array<std::vector<uint8_t>, 2> px;
    for (const bool plain : {false, true}) {
        e.post([=](Engine& g) { g.setOverlays(plain ? LOOK_PLAIN : 0); });
        v.frames(4);
        px[plain] = e.readPixels();
    }
    return px;
}

// Threads of gas side by side in the picture that lie far behind each other, and a wide cloud between them. No single depth is right for
// the cloud there: from dot to dot it is behind the threads that are nearer and before the others.
TEST("space/a wide cloud is behind the near ones and before the far ones of threads of gas right beside each other") {
    constexpr uint32_t kCount = 8192;
    View v(kCount, {{BodyType::Star, 1.0f, 0.3f, {-2.0f, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {2.0f, 0, 0}}}, 0.68f, 0.36f);
    if (!v.ok) return;
    SavedRun run = begun(v);
    const float mass = float(2 * 0.2557 / kCount), dot = 0.0045f;  // one of the picture of the gas, as an angle
    for (const std::vector<float>& threads : {std::vector<float>{6.0f, 24.0f}, {6.0f, 15.0f, 24.0f}}) {
        std::mt19937 random(7);
        const auto spread = [&] { return float(random()) / float(random.max()) * 2 - 1; };
        const int kinds = int(threads.size());
        for (Snapshot& m : run.moments) {
            std::shared_ptr<uint32_t[]> words(new uint32_t[kCount * SNAPSHOT_WORDS]);
            for (uint32_t i = 0; i < kCount; ++i) {
                const bool cloud = i % 2;
                const int kind = int(i / 2) % kinds;
                const float depth = cloud ? 16.5f : threads[kind], size = (cloud ? 20.0f : 1.0f) * dot * depth;
                const float aside = cloud ? 150 * spread() : 4.0f * float(kinds * (int(random() % 6) - 3) + kind) + 1.0f + spread();
                place(&words[i * SNAPSHOT_WORDS], {15 - depth, aside * dot * depth, (cloud ? 120 : 30) * spread() * dot * depth}, size, mass, 0.05f);
            }
            m.words = std::move(words);
        }
        const auto px = bothWays(v, run, {{0, 0, 0}, 15, 0, 0});
        const Gap gap = between(px[0], px[1]);
        std::printf("    %d threads: %.2f of 255 apart on average, a square by %.1f at most, %.2f %% of all dots by more than 16\n", kinds, gap.mean, gap.square, 100 * gap.dots);
        CHECK(gap.mean > 0);  // it is drawn in two ways
        CHECK(gap.mean < 3 && gap.square < 12 && gap.dots < 0.005);
    }
    CHECK(v.engine.device().validationErrors() == 0);
}

// How plain a line around the middle of the picture is at most, 1 if there is none: by how much more the light bends across one ring of
// dots than across the others, `from` to `to` dots away.
double lineAround(const std::vector<uint8_t>& px, int from, int to) {
    constexpr int kTurns = 720;
    const auto light = [&](double r, int k) {
        const double turn = k * 2 * kPi / kTurns, x = kWide * 0.5 - 0.5 + r * std::cos(turn), y = kHigh * 0.5 - 0.5 + r * std::sin(turn);
        const uint32_t i = uint32_t(x), j = uint32_t(y);
        return std::lerp(std::lerp(brightness(px, i, j), brightness(px, i + 1, j), x - i), std::lerp(brightness(px, i, j + 1), brightness(px, i + 1, j + 1), x - i), y - j);
    };
    std::vector<double> bends;
    for (int r = from; r < to; ++r) {
        bends.push_back(0);
        for (int k = 0; k < kTurns; ++k) bends.back() += std::abs(light(r - 1, k) - 2 * light(r, k) + light(r + 1, k));
    }
    std::ranges::sort(bends);
    return bends.back() / bends[bends.size() / 2];
}

// The gas of a star that is whole ends at a sharp rim. Before that there may be other gas, which has none there. And while a star is torn
// up its gas goes on beyond where its rim was.
TEST("space/there is no line where the rim of a star is hidden, or is no more") {
    constexpr uint32_t kCount = 4096;
    constexpr float kAside = 2, kGrown = 1.9f;
    constexpr double kAway = 5;
    View v(kCount, {{BodyType::Star, 1.0f, 0.3f, {-kAside, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {kAside, 0, 0}}}, 1, 1);
    if (!v.ok) return;
    const SavedRun begin = begun(v);
    for (const bool hidden : {true, false}) {
        std::mt19937 random;
        const SavedRun run = laid(begin, [&](uint32_t i, uint32_t* w) {
            if (i == 0) random.seed(7);
            // The other star is a cloud between the eye and the first one, or a quarter of that is blown away to all sides.
            const bool other = i >= kCount / 2;
            if (other != hidden || (!hidden && random() % 4 != 0)) return;
            const Vec3f p = decodePosition(w[0], w[1], 256.0f);
            const float flat = hidden ? 0.5f : 1.0f, x = p.x + (other ? -kAside : kAside);
            put(w, {x * kGrown - kAside, p.y * kGrown * flat - (hidden ? 1.2f : 0.0f), p.z * kGrown});
            pack(w, 1 / (kGrown * kGrown * kGrown * flat));
        });
        const auto px = bothWays(v, run, {{-kAside, 0, 0}, kAway, -kPi / 2, 0});
        const CameraMatrices m = v.engine.camera().matrices();
        float x, y, depth;
        m.project({-kAside, 0, 0}, x, y, depth);
        CHECK_NEAR(x, kWide * 0.5, 1.0);
        CHECK_NEAR(y, kHigh * 0.5, 1.0);
        const float radius = 1 / m.pixelSize(depth);
        for (const bool plain : {false, true}) {
            const double line = lineAround(px[plain], int(0.65f * radius), int(1.1f * radius));
            std::printf("    its rim is %s, %s: a line %.2f times as plain as any other\n", hidden ? "hidden" : "no more", plain ? "each cloud at every dot" : "as a phone draws it", line);
            CHECK(line < 2);
        }
    }
    CHECK(v.engine.device().validationErrors() == 0);
}

// The picture of the gas has larger dots than what is shown. The rim of a star is a smooth line all the same, before other gas as well.
TEST("space/the rim of a star before hot gas is a smooth line and has no stairs") {
    constexpr uint32_t kCount = 8192;
    constexpr float kAside = 4, kGrown = 2.5f;
    View v(kCount, {{BodyType::Star, 1.0f, 0.3f, {-kAside, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {kAside, 0, 0}}}, 1, 0.36f);
    if (!v.ok) return;
    v.engine.post([](Engine& g) { g.setGasSoftness(1); });  // the threads on its surface are as bright as the gas behind it
    const auto px = bothWays(v, laid(begun(v), [&](uint32_t i, uint32_t* w) {
        if (i < kCount / 2) return;
        const Vec3f p = decodePosition(w[0], w[1], 256.0f);
        put(w, {(p.x - kAside) * kGrown - kAside, p.y * kGrown + 4, p.z * kGrown});  // a cloud behind the other one
        pack(w, 1 / (kGrown * kGrown * kGrown), 10);
    }), {{-kAside, 0, 0}, 5, -kPi / 2, 0})[0];
    // The gas is blue, the star in the middle of the picture is not. In each direction: how far out the one takes over from the other.
    const auto blue = [&](double r, double turn) {
        const double x = kWide * 0.5 - 0.5 + r * std::cos(turn), y = kHigh * 0.5 - 0.5 + r * std::sin(turn);
        const uint32_t i = uint32_t(x), j = uint32_t(y);
        const auto at = [&](uint32_t column, uint32_t row) { return double(px[4 * (size_t(row) * kWide + column) + 2]); };
        return std::lerp(std::lerp(at(i, j), at(i + 1, j), x - i), std::lerp(at(i, j + 1), at(i + 1, j + 1), x - i), y - j);
    };
    int radius = 0;
    double steepest = 0;
    for (int r = 50; r < 200; ++r) {
        double rise = 0;
        for (int k = 0; k < 360; ++k) rise += blue(r + 1, k * kPi / 180) - blue(r - 1, k * kPi / 180);
        if (rise > steepest) steepest = rise, radius = r;
    }
    constexpr double kPast = 5, kStep = 0.25;
    constexpr int kSteps = int(2 * kPast / kStep), kEnd = 8, kNear = 6;
    const int turns = int(2 * kPi * radius);  // one to a dot
    std::vector<double> rim;
    for (int k = 0; k < turns; ++k) {
        double sum = 0, in = 0, out = 0;
        for (int n = 0; n < kSteps; ++n) {
            const double light = blue(radius - kPast + n * kStep, k * 2 * kPi / turns);
            sum += light / kSteps;
            in += n < kEnd ? light / kEnd : 0;
            out += n >= kSteps - kEnd ? light / kEnd : 0;
        }
        CHECK(out - in > 50);
        rim.push_back((out - sum) / (out - in) * 2 * kPast);
    }
    double off = 0;
    for (int k = 0; k < turns; ++k) {
        double around = 0;
        for (int j = -kNear; j <= kNear; ++j) around += rim[size_t((k + j + turns) % turns)] / (2 * kNear + 1);
        off += std::abs(rim[size_t(k)] - around) / turns;
    }
    std::printf("    its rim, %d dots from its middle, is off a smooth line by %.2f of them on average\n", radius, off);
    CHECK(off < 0.2);
    CHECK(v.engine.device().validationErrors() == 0);
}

// Where another star strikes, gas piles up. The far side of a star does not know of that yet.
TEST("space/a star that is struck on one side keeps its face and its rim on the other") {
    constexpr uint32_t kCount = 8192;
    constexpr float kAside = 4, kFlat = 0.3f, kPacked = 5;
    View v(kCount, {{BodyType::Star, 1.0f, 0.3f, {-kAside, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {kAside, 0, 0}}}, 1, 1);
    if (!v.ok) return;
    const SavedRun begin = begun(v), struck = laid(begin, [&](uint32_t i, uint32_t* w) {
        const Vec3f p = decodePosition(w[0], w[1], 256.0f);
        const float x = p.x + kAside;
        if (i >= kCount / 2 || x < kFlat) return;
        put(w, {kFlat + (x - kFlat) / kPacked - kAside, p.y, p.z});
        pack(w, kPacked, kPacked);
    });
    const CameraPose from{{-kAside, 0, 0}, 5, -kPi / 2, 0};
    const std::vector<uint8_t> alone = bothWays(v, begin, from)[0], px = bothWays(v, struck, from)[0];
    const CameraMatrices m = v.engine.camera().matrices();
    float x, y, depth;
    m.project({-kAside, 0, 0}, x, y, depth);
    const float radius = 1 / m.pixelSize(depth);
    double sky = 0, sum[2] = {}, squares[2] = {}, both = 0;
    int dots[2] = {};
    for (uint32_t row = 0; row < kHigh; ++row)
        for (uint32_t column = 0; column < kWide; ++column) {
            const float right = (column + 0.5f - x) / radius, out = std::hypot(right, (row + 0.5f - y) / radius);
            if (right > -0.1f || out > 1.3f || (out > 0.8f && out < 0.9f)) continue;  // close to the rim the pattern is all lines
            const double was = brightness(alone, column, row) / 3.0, is = brightness(px, column, row) / 3.0;
            ++dots[out > 0.9f];
            if (out > 0.9f) {
                sky += std::abs(is - was);
                continue;
            }
            sum[0] += was, sum[1] += is, squares[0] += was * was, squares[1] += is * is, both += was * is;
        }
    // Its pattern may move by a few dots, but it is the same one: 1 = nothing has changed, 0 = it is another star.
    const double n = dots[0], same = (both / n - sum[0] * sum[1] / (n * n)) / std::sqrt((squares[0] / n - sum[0] * sum[0] / (n * n)) * (squares[1] / n - sum[1] * sum[1] / (n * n)));
    std::printf("    the far side of its face is the same by %.2f and %.1f of 255 brighter, the rim and the sky beside it differ by %.1f\n", same, (sum[1] - sum[0]) / n, sky / dots[1]);
    CHECK(dots[0] > 1000 && dots[1] > 1000);
    CHECK(same > 0.7);
    CHECK(std::abs(sum[1] - sum[0]) / n < 6);
    CHECK(sky / dots[1] < 3);
    CHECK(v.engine.device().validationErrors() == 0);
}

// Late in a merger one star is half inside the other. The arcs that stand on the one behind are behind the other's face as well.
TEST("space/nothing of a star is seen through the one right in front of it") {
    constexpr uint32_t kCount = 8192;
    constexpr float kAside = 4, kBefore = 0.6f;
    View v(kCount, {{BodyType::Star, 1.0f, 0.3f, {-kAside, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {kAside, 0, 0}}}, 1, 1);
    if (!v.ok) return;
    const SavedRun begin = begun(v);
    std::vector<uint8_t> px[2];
    for (const bool there : {false, true})  // or it is far away
        px[there] = bothWays(v, laid(begin, [&](uint32_t i, uint32_t* w) {
            const Vec3f p = decodePosition(w[0], w[1], 256.0f);
            if (i >= kCount / 2) put(w, {p.x - 2 * kAside, p.y - kBefore, p.z});
            else if (!there) put(w, {p.x - 60, p.y, p.z});
        }), {{-kAside, 0, 0}, 5, -kPi / 2, 0})[0];
    const CameraMatrices m = v.engine.camera().matrices();
    float x, y, depth;
    m.project({-kAside, -kBefore, 0}, x, y, depth);
    const float radius = 1 / m.pixelSize(depth);
    double sum = 0, most = 0;
    int dots = 0;
    for (uint32_t row = 0; row < kHigh; ++row)
        for (uint32_t column = 0; column < kWide; ++column) {
            if (std::hypot(column + 0.5f - x, row + 0.5f - y) > 0.8f * radius) continue;
            const double off = std::abs(brightness(px[1], column, row) - brightness(px[0], column, row)) / 3.0;
            sum += off;
            most = std::max(most, off);
            ++dots;
        }
    std::printf("    the face of the one in front differs by %.2f of 255, by %.0f at most\n", sum / dots, most);
    CHECK(sum / dots < 0.2 && most < 8);
    CHECK(v.engine.device().validationErrors() == 0);
}

// Black holes part the picture into layers, one behind the other. A star that such a depth cuts through belongs to two of them.
TEST("space/a star looks the same wherever in depth a black hole beside it is") {
    constexpr float kAside = 2;
    View v(4096, {{BodyType::Star, 1.0f, 0.3f, {-kAside, 0, 0}}, {BodyType::Hole, 1.0f, 0, {kAside, 0, 0}}}, 1, 1);
    if (!v.ok) return;
    const SavedRun begin = begun(v);
    std::vector<uint8_t> clear;
    for (const float behind : {-3.0f, -0.5f, -0.1f, 0.1f, 0.5f, 3.0f}) {
        SavedRun run = begin;
        for (Snapshot& m : run.moments) m.state.hole[0].y = behind;
        const std::vector<uint8_t> px = bothWays(v, run, {{-kAside, 0, 0}, 5, -kPi / 2, 0})[0];
        if (clear.empty()) clear = px;
        double sum = 0;
        int dots = 0;
        for (uint32_t row = 0; row < kHigh; ++row)
            for (uint32_t column = 0; column < kWide * 3 / 4; ++column, ++dots) sum += std::abs(brightness(px, column, row) - brightness(clear, column, row)) / 3.0;
        std::printf("    %.1f radii behind its middle: %.2f of 255 apart\n", behind, sum / dots);
        CHECK(sum / dots < 0.5);
    }
    CHECK(v.engine.device().validationErrors() == 0);
}

// How bright the dots up to `reach` from there are, of 255.
double lightAround(const std::vector<uint8_t>& px, int x, int y, int reach) {
    double sum = 0;
    for (int row = y - reach; row <= y + reach; ++row)
        for (int column = x - reach; column <= x + reach; ++column) sum += brightness(px, uint32_t(column), uint32_t(row));
    return sum / (3.0 * (2 * reach + 1) * (2 * reach + 1));
}

// The darkest sunspot, at most `reach` dots from there.
struct Sunspot { int x, y; double light; };
Sunspot sunspotAt(const std::vector<uint8_t>& px, int x, int y, int reach) {
    Sunspot spot{x, y, 1e9};
    for (int row = y - reach; row <= y + reach; ++row)
        for (int column = x - reach; column <= x + reach; ++column)
            if (const double light = lightAround(px, column, row, 1); light < spot.light) spot = {column, row, light};
    return spot;
}

// A star knows nothing of the one that has struck it until the shock gets there. After that it is never calm again.
TEST("space/the far side of a star stays calm until the shock gets there") {
    constexpr float kFast = 0.7f;
    View v(8192, {{BodyType::Star, 1.0f, 0.3f, {-1.0f, 0, 0}, {kFast, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {1.0f, 0, 0}, {-kFast, 0, 0}}}, 1, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    Sunspot spot{kWide / 2, kHigh / 2, 0};
    int reach = 60;
    for (const double hours : {0.03, 0.28, 0.46}) {
        e.post([](Engine& g) { g.mode() == RunMode::Staged ? g.start() : g.resume(); });
        for (int i = 0; i < 4000 && e.frameClock().hours < hours; ++i) v.frames(1);
        e.post([](Engine& g) {
            g.pause();
            g.pinch(1, 0, 0);  // a camera held by hand
        });
        v.frames(3);
        e.waitForAnalysis();
        const double x = -1 + kFast * e.frameClock().hours / units::hours(1.0);  // it flies on as before
        const_cast<Camera&>(e.camera()).jumpTo({{x, 0, 0}, 5, kPi, 0});
        v.frames(3);
        const auto px = e.readPixels();
        spot = sunspotAt(px, spot.x, spot.y, reach);
        reach = 6;
        const double share = spot.light / lightAround(px, kWide / 2, kHigh / 2, 40);
        std::printf("    after %.2f h a sunspot there is %.2f as bright as all around it\n", e.frameClock().hours, share);
        CHECK(hours < 0.4 ? share < 0.35 : share > 0.5);
    }
    CHECK(e.device().validationErrors() == 0);
}

// The width of a particle follows its density only so fast and only so far. Whether a shock has been at its gas is told by the density
// itself, live and played back: gas that is squeezed or drawn out stays calm, and gas that was struck does not.
TEST("space/gas is calm or struck by its density and its heat, however wide it is drawn") {
    struct Case { float first, more, rho, wide, million; };
    std::vector<Case> cases;
    const auto heatFor = [](float rho, float entropy) {  // in millions of kelvin
        double low = -20, high = 20;  // its logarithm
        for (int k = 0; k < 60; ++k) (gasEntropy(rho, float(std::exp(0.5 * (low + high)))) < entropy ? low : high) = 0.5 * (low + high);
        return float(std::exp(low));
    };
    for (const float first : {0.0f, 4.0f, 10.0f, 25.0f})  // its entropy
        for (const float more : {-0.1f, 0.0f, 0.1f, 0.4f, 0.7f, 3.0f})  // that a shock has added
            for (const float rho : {2.5e-7f, 1e-4f, 0.06f, 5.0f, 200.0f})
                for (const float wide : {0.5f, 1.0f, 2.0f}) {
                    const float million = heatFor(rho, first + more);
                    if (million > GAS_COLDEST && million < 1e4f) cases.push_back({first, more, rho, wide, million});
                }
    const uint32_t count = uint32_t(cases.size()) + 1;  // and one that a black hole has swallowed
    CHECK(count > 200);
    vk::Device& device = test::gpu().device;
    SimSettings settings;
    settings.stars = true;
    settings.particles = count;
    settings.totalMass = 4e-3 * count;  // so large that the thinnest of them are drawn as wide as the solver allows and no wider
    GpuSim sim(device, *test::gpu().sort);
    sim.configure(settings);
    const unsigned char letter = 255;
    Renderer renderer(device, *test::gpu().sort, VK_FORMAT_R8G8B8A8_UNORM, FontAtlas{1, 1, &letter});
    renderer.bindSim(sim);
    renderer.setMaterials(std::vector<uint32_t>(count), false);
    const Renderer::SlotInputs in = renderer.inputs(0);
    gpu::FrameUniforms& u = *in.uniforms;
    u = {};
    u.camForward = {0, 1, 0, 0};
    u.planet.w = u.planetVel.w = 1;
    u.mode = {0, LOOK_SPACE, count, 0};
    u.gas.x = 1e9f;
    std::vector<ParticleInit> gas(count);
    for (uint32_t i = 0; i < count; ++i) {
        const Case c = i + 1 < count ? cases[i] : Case{0, 0, 0, 1, 1};
        gas[i] = {};
        gas[i].rho = (c.rho > 0 ? c.rho : 1.0f) / (c.wide * c.wide * c.wide);  // as wide as that would be
        gas[i].foundRho = c.rho;
        gas[i].tempK = 1e6f * c.million;
        gas[i].u = c.rho > 0 ? gasEnergy(c.rho, c.million) : 1.0f;
        gas[i].surface = {0, 0, 0.5f};
        in.homes[2 * i] = 0;
        in.homes[2 * i + 1] = uint32_t(std::lround((c.first - HOME_ENTROPY_FROM) / HOME_ENTROPY * 65535)) << 16;
        for (uint32_t* w : {in.snapA + i * SNAPSHOT_WORDS, in.snapB + i * SNAPSHOT_WORDS}) {
            place(w, {}, 1, 1, gas[i].u);
            w[4] = c.rho > 0 ? half(256 * c.rho) : 0;
        }
    }
    vk::Buffer upload = device.createBuffer(sim.stagingBytes(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, vk::Memory::Upload);
    device.immediate([&](VkCommandBuffer cmd) { sim.recordUpload(cmd, upload, gas); });
    const auto shown = [&](Renderer::Source source, float fresh) {
        const bool live = source == Renderer::Source::Live;
        u.replay = {live ? fresh : 0.0f, 0.1f, sim.config().particleMass, sim.config().eta};
        device.immediate([&](VkCommandBuffer cmd) { renderer.recordPrepare(cmd, 0, source); });
        return test::download<gpu::RenderParticle>(renderer.particles(), count);
    };
    for (const Renderer::Source source : {Renderer::Source::Replay, Renderer::Source::Live}) {
        const std::vector<gpu::RenderParticle> p = shown(source, 1);
        double worst = 0, wide = 0;
        for (uint32_t i = 0; i + 1 < count; ++i) {
            const Case& c = cases[i];
            const double t = std::clamp((c.more - 0.2) / 0.4, 0.0, 1.0), off = std::abs((p[i].attr.z >> 24) / 255.0 - (1 - t * t * (3 - 2 * t)));
            if (off > 0.06)
                std::printf("    a shock has added %.1f to %.0f at a density of %.1e, %.1f times as wide: %.2f calm\n", c.more, c.first, c.rho, c.wide, (p[i].attr.z >> 24) / 255.0);
            worst = std::max(worst, off);
            wide = std::max(wide, std::abs(3 * std::log(double(p[i].posH.w) * std::cbrt(c.rho / sim.config().particleMass) / sim.config().eta)));
        }
        std::printf("    %s: %.3f off at most. By their width some would be %.1f calmer or hotter than they are\n", source == Renderer::Source::Live ? "live" : "played back", worst, wide);
        CHECK(worst <= 0.06);
        CHECK(wide > 1.5);  // else the scene tells nothing
        CHECK((p.back().attr.y & 1) == 1 && p.back().attr.z >> 24 == 0);
    }
    // New results are blended in over some pictures. They arrive, and then nothing flickers.
    for (uint32_t i = 0; i < count; ++i) in.homes[2 * i + 1] = i % 2 ? 0xFFFF0000u : 0;
    shown(Renderer::Source::Live, 1);
    for (uint32_t i = 0; i < count; ++i) in.homes[2 * i + 1] = i % 2 ? 0 : 0xFFFF0000u;
    std::vector<gpu::RenderParticle> on;
    for (int k = 0; k < 30; ++k) on = shown(Renderer::Source::Live, 0.3f);
    const std::vector<gpu::RenderParticle> next = shown(Renderer::Source::Live, 0.3f), end = shown(Renderer::Source::Live, 1);
    int late = 0, flicker = 0;
    for (uint32_t i = 0; i < count; ++i) late += on[i].attr.z != end[i].attr.z, flicker += next[i].attr.z != on[i].attr.z;
    std::printf("    of %u, %d do not arrive and %d flicker\n", count, late, flicker);
    CHECK(late == 0 && flicker == 0);
    device.destroy(upload);
    CHECK_VALIDATION();
}

// What another star has struck off hangs in front of the surface it came from, and hides it.
TEST("space/no sunspot is seen on the hot gas in front of it") {
    constexpr uint32_t kCount = 8192;
    constexpr float kAside = 4;
    View v(kCount, {{BodyType::Star, 1.0f, 0.3f, {-kAside, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {kAside, 0, 0}}}, 1, 1);
    if (!v.ok) return;
    const SavedRun begin = begun(v);
    const CameraPose from{{-kAside, 0, 0}, 5, -kPi / 2, 0};
    const std::vector<uint8_t> clear = bothWays(v, begin, from)[0];
    const Sunspot spot = sunspotAt(clear, kWide / 2, kHigh / 2, 60);
    const CameraMatrices m = v.engine.camera().matrices();
    const SavedRun run = laid(begin, [&](uint32_t i, uint32_t* w) {
        const Vec3f p = decodePosition(w[0], w[1], 256.0f);
        float x, y, depth;
        if (i >= kCount / 2 || p.y > 0 || std::hypot(p.x + kAside, p.y, p.z) < 0.6f || !m.project(p, x, y, depth) || std::hypot(x - spot.x, y - spot.y) > 90) return;
        put(w, {p.x, p.y - 0.5f, p.z});
        pack(w, 1, 5);
    });
    const std::vector<uint8_t> px = bothWays(v, run, from)[0];
    const Sunspot hidden = sunspotAt(px, spot.x, spot.y, 10);
    const double seen = spot.light / lightAround(clear, spot.x, spot.y, 25), left = hidden.light / lightAround(px, spot.x, spot.y, 25);
    std::printf("    a sunspot is %.2f as bright as all around it, and %.2f where hot gas is in front of it\n", seen, left);
    CHECK(seen < 0.35 && left > 0.6);
    CHECK(v.engine.device().validationErrors() == 0);
}

// Where matter was at first changes so slowly over gas that is drawn out far that from close by it differs by less from dot to dot
// than the picture of that can hold. The patterns that are made of it must be larger than a dot all the same.
TEST("space/gas that is drawn out far shows wisps and no sand from close by") {
    View v(4096, {{BodyType::Hole, 1e6f}, {BodyType::Star, 1.0f, 0.3f, {40.0f, 0, 0}, {0, 158.0f, 0}}}, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) {
        g.setGasSoftness(1);  // without the sparks in it, those are meant to stand out
        g.start();
    });
    for (int i = 0; i < 4000 && e.frameClock().hours < 0.25; ++i) v.frames(1);
    e.post([](Engine& g) {
        g.pause();
        g.pinch(1, 0, 0);  // a camera held by hand
    });
    v.frames(3);
    e.waitForAnalysis();
    constexpr double kYaw = 0.6, kPitch = 0.9, kAway = 0.2;
    const Vec3d back{std::cos(kPitch) * std::cos(kYaw), std::cos(kPitch) * std::sin(kYaw), std::sin(kPitch)};
    int stray = 0, all = 0;  // dots that are brighter or darker than those on both sides of them
    for (const double out : {0.4, 0.5}) {
        const_cast<Camera&>(e.camera()).setLeast(0.05);
        const_cast<Camera&>(e.camera()).jumpTo({toDouble(e.scene().middle) + back * out, kAway, kYaw, kPitch});
        const std::vector<uint8_t> px = v.rested();
        for (uint32_t y = kHigh / 4; y < 3 * kHigh / 4; ++y)
            for (uint32_t x = kWide / 4; x < 3 * kWide / 4; ++x, all += 2) {
                const int here = 2 * brightness(px, x, y);
                stray += std::abs(brightness(px, x + 1, y) + brightness(px, x - 1, y) - here) > 20;
                stray += std::abs(brightness(px, x, y + 1) + brightness(px, x, y - 1) - here) > 20;
            }
    }
    std::printf("    at %.3f h %.3f %% of the dots stand out from the ones beside them\n", e.frameClock().hours, 100.0 * stray / all);
    CHECK(e.frameClock().hours >= 0.25);
    CHECK_LT(100.0 * stray / all, 0.3);
    CHECK(e.device().validationErrors() == 0);
}

// How many dots are much brighter than those on both sides of them, in percent. Few points of the sky are.
double sparksIn(const std::vector<uint8_t>& px) {
    size_t sparks = 0;
    for (uint32_t y = 1; y + 1 < kHigh; ++y)
        for (uint32_t x = 1; x + 1 < kWide; ++x) {
            const int here = 2 * brightness(px, x, y) - 400;
            sparks += here > brightness(px, x + 1, y) + brightness(px, x - 1, y) && here > brightness(px, x, y + 1) + brightness(px, x, y - 1);
        }
    return 100.0 * double(sparks) / (kWide * kHigh);
}

// What a crash flings out was drawn as fog once: no particle to be seen any more, whatever one did.
TEST("space/gas that a crash has flung out is sharp sparks, and the fuzziness melts them little by little") {
    View v(16384, {{BodyType::Star, 1.0f, 0.3f, {-1.0f, 0, 0}, {1.8f, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {1.0f, 0, 0}, {-1.8f, 0, 0}}}, 1, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.post([](Engine& g) { g.start(); });
    for (int i = 0; i < 4000 && e.frameClock().hours < 0.8; ++i) v.frames(1);
    e.post([](Engine& g) { g.pause(); });
    v.frames(3);
    e.waitForAnalysis();
    CHECK(e.frameClock().hours >= 0.8);
    for (const uint32_t view : {VIEW_THERMAL, VIEW_VELOCITY, VIEW_MATERIAL}) {
        std::vector<uint8_t> last;
        double sparks[2] = {}, least = 255;  // sharp and soft, and how much each quarter of the slider changes
        for (const float soft : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
            e.post([=](Engine& g) {
                g.setViewMode(view);
                g.setGasSoftness(soft);
            });
            const std::vector<uint8_t> px = v.rested();
            if (soft == 0 || soft == 1) sparks[soft == 1] = sparksIn(px);
            if (!last.empty()) least = std::min(least, apart(px, last));
            last = px;
        }
        std::printf("    view %u: %.3f %% of the dots are sparks when it is sharp, %.3f %% when it is soft, and a quarter of the way there changes %.1f of 255 at least\n", view, sparks[0], sparks[1], least);
        CHECK(sparks[0] > 0.3);
        CHECK(sparks[1] < 0.05);
        CHECK(least > 1);
    }
    CHECK(e.device().validationErrors() == 0);
}

// Every switch and slider of the look page (LookPage in ui/ViewTools.kt) does something for stars, or it is gray there. Whoever makes one of
// them gray or lets go of it there does so here as well.
TEST("space/what the look page offers for stars changes the picture at any time, and what is gray there never does") {
    // Two suns that meet, and a black hole: among several bodies nothing else has a Roche limit.
    View v(6000, {{BodyType::Star, 1.0f, 0.3f, {-4.5f, 0, 0}, {1.4f, 0.1f, 0}}, {BodyType::Star, 1.0f, 0.3f, {4.5f, 0, 0}, {-1.4f, -0.1f, 0}}, {BodyType::Hole, 2.0f, 0.3f, {0, 9, 0}}}, 1, 1);
    if (!v.ok) return;
    Engine& e = v.engine;
    e.attachOffscreen(kWide / 2, kHigh / 2, 1.0f);
    struct Step { std::string name; bool seen; std::function<void(Engine&)> set; };  // one after the other, and each picture beside the one before
    const auto walk = [](bool lines) {
        std::vector<Step> steps;
        for (const float soft : {0.1f, 0.5f, 1.0f, 0.0f}) steps.push_back({"Fuzziness at " + std::to_string(int(100 * soft)), true, [=](Engine& g) { g.setGasSoftness(soft); }});
        for (const bool on : {true, false}) steps.push_back({"Cut open", true, [=](Engine& g) { g.setCutOpen(on); }});
        for (const auto& [name, bit] : {std::pair{"Grid", OVERLAY_GRID}, {"Roche limit", OVERLAY_ROCHE}, {"Labels", OVERLAY_LABELS}, {"Trails", OVERLAY_TRAILS}})
            for (const uint32_t on : {bit, 0u})
                if (lines) steps.push_back({name, true, [=](Engine& g) { g.setOverlays(on); }});
        for (const bool on : {true, false})
            steps.push_back({"what is gray", false, [=](Engine& g) {
                g.setWorlds(on), g.setSunlight(on), g.setLiquidSkin(on), g.setShockInside(on), g.setDebrisRain(on), g.setVapor(on), g.setSea(on);
                g.setSoftness(on ? 1.0f : 0.0f);  // that of planets
                g.setOverlays(on ? OVERLAY_ESCAPE | OVERLAY_SHOCKS : 0);
            }});
        return steps;
    };
    const auto rested = [&] {
        for (int i = 0; i < 60 && e.frame(v.now += 0.1); ++i) {}
        return e.readPixels();
    };
    const auto check = [&](const char* when) {
        v.frames(60);  // new results are blended in over some pictures
        e.post([](Engine& g) { g.pinch(1, 0, 0); });  // a camera held by hand, or it creeps on
        for (const uint32_t view : {VIEW_THERMAL, VIEW_VELOCITY, VIEW_MATERIAL}) {
            e.post([=](Engine& g) { g.setViewMode(view); });
            const std::vector<uint8_t> first = rested();
            std::vector<uint8_t> last = first;
            for (const Step& s : walk(view == VIEW_THERMAL)) {
                e.post(s.set);
                const std::vector<uint8_t> px = rested();
                size_t dots = 0;
                for (size_t i = 0; i < px.size(); i += 4) dots += std::abs(px[i] - last[i]) + std::abs(px[i + 1] - last[i + 1]) + std::abs(px[i + 2] - last[i + 2]) > 6;
                if (s.seen ? dots < 15 : px != last) std::printf("    %s, view %u: %s changes %zu dots\n", when, view, s.name.c_str(), dots);
                CHECK(s.seen ? dots >= 15 : px == last);
                last = px;
            }
            CHECK(last == first);  // all of it is off again
        }
    };
    v.frames(60);
    e.post([](Engine& g) {
        g.setGasSoftness(0);
        g.setShare(0);  // or their gas boils on
    });
    check("before START");
    e.post([](Engine& g) {
        g.setShare(1);
        g.start();
    });
    for (int i = 0; i < 4000 && e.frameClock().hours < 0.7; ++i) v.frames(1);
    e.post([](Engine& g) { g.pause(); });
    v.frames(3);
    e.waitForAnalysis();
    CHECK(e.frameClock().hours >= 0.7);
    check("while they crash");
    e.post([](Engine& g) { g.scrubTo(0.4); });
    check("played back");
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/played back, matter is there until a black hole has it, and no longer") {
    // Each of them is swallowed whole in between two moments that are kept.
    const std::vector<PlacedBody> star = {{BodyType::Hole, 1e5f}, {BodyType::Star, 1.0f, 0.3f, {5.0f, 0, 0}, {-250.0f, 0, 0}}};
    const std::vector<PlacedBody> planet = {{BodyType::Hole, 10.0f}, {BodyType::Planet, 1.0f, 0.3f, {12.0f, 0, 0}, {-200.0f, 0, 0}}};
    for (const auto& scene : {star, planet}) {
        View v(4096, scene);
        if (!v.ok) return;
        Engine& e = v.engine;
        v.frames(50);
        e.post([](Engine& g) { g.start(); });
        const Recorder& r = e.recorder();
        for (int i = 0; i < 400 && (r.empty() || r.back().state.living > 0); ++i) v.frames(1);
        e.post([](Engine& g) { g.pause(); });
        v.frames(3);
        e.waitForAnalysis();
        size_t gone = 0;  // the first moment without it
        while (gone < r.size() && r[gone].state.living > 0) ++gone;
        CHECK(gone > 0 && gone < r.size());
        if (gone == 0 || gone >= r.size()) return;
        const double a = r[gone - 1].time, b = r[gone].time;
        const auto light = [&](double share) {  // bright dots around the middle of the matter
            e.post([=](Engine& g) { g.scrubTo(units::hours(std::lerp(a, b, share))); });
            const std::vector<uint8_t> px = v.rested();
            float x = 0, y = 0, depth = 0;
            e.camera().matrices().project(e.scene().middle, x, y, depth);
            int sum = 0;
            for (uint32_t row = 0; row < kHigh; ++row)
                for (uint32_t column = 0; column < kWide; ++column)
                    sum += std::hypot(float(column) - x, float(row) - y) < 40 && brightness(px, column, row) > 400;
            return sum;
        };
        const int there = light(0), still = light(0.01), late = light(0.99), none = light(1);
        std::printf("    %u particles went between %.3f and %.3f h. Bright dots: %d at first, %d right after, %d shortly before the end, %d then\n",
                    r[gone - 1].state.living, units::hours(a), units::hours(b), there, still, late, none);
        CHECK(there > 150 && std::abs(double(still) / there - 1) < 0.2);
        if (scene[1].type == BodyType::Planet) CHECK(late == 0 && none == 0);  // a star makes the disc around a hole shine
        CHECK(e.device().validationErrors() == 0);
    }
}

TEST("space/a fast star and its name go on together from a recorded moment") {
    View v(4096, {{BodyType::Hole, 1e5f}, {BodyType::Star, 1.0f, 0.3f, {60.0f, 0, 0}, {-28.0f, 6.0f, 0}}});
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(50);
    e.post([](Engine& g) { g.start(); });
    for (int i = 0; i < 400 && e.frameClock().hours < 0.15; ++i) v.frames(1);
    e.waitForAnalysis();
    e.post([](Engine& g) { g.scrubTo(0.1); });
    v.rested();
    e.post([](Engine& g) { g.branchHere(); });
    double most = 0, wide = 0;
    const double from = e.frameClock().hours;
    for (int i = 0; i < 30; ++i) {
        e.frame(v.now += 1.0 / 60);
        const CameraMatrices m = e.camera().matrices();
        const SceneBody& star = *e.scene().find(2);
        float x = 0, y = 0, depth = 0;
        CHECK(m.project(star.pos, x, y, depth));
        wide = star.radius / m.pixelSize(depth);
        const Spot disc = discAt(e.readPixels(), x, y, 1.6 * wide);
        most = std::max(most, std::hypot(disc.x - x, disc.y - y) / wide);
    }
    std::printf("    from %.3f to %.3f h a star %.0f dots in radius was %.3f of that beside its place at most\n", from, e.frameClock().hours, wide, most);
    CHECK(e.frameClock().hours > from + 0.05);
    CHECK_LT(most, 0.1);
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/live, time goes evenly where a star is torn, and its matter is where the clock says") {
    // The solver's steps get much shorter there and longer again.
    View v(4096, {{BodyType::Hole, 1e5f}, {BodyType::Star, 1.0f, 0.3f, {45.0f, 0, 0}, {-40.0f, 21.0f, 0}}});
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(50);
    e.post([](Engine& g) { g.start(); });
    v.frames(1);
    e.post([](Engine& g) {  // steered by hand, the camera stands still
        g.touchDown(100, 100);
        g.touchMove(101, 100);
        g.touchUp(0, 0);
    });
    struct Look { double hours; float x, y; Spot disc; };
    std::vector<Look> live;
    double least = 1e9, most = 0;
    for (int i = 0; i < 2000 && e.frameClock().hours < 0.28; ++i) {
        const double hours = e.frameClock().hours;  // of the picture that comes now. The physics goes on after it
        e.frame(v.now += 1.0 / 60);
        if (hours > 0) least = std::min(least, e.frameClock().hours - hours), most = std::max(most, e.frameClock().hours - hours);
        const SceneBody* star = e.scene().find(2);
        float x = 0, y = 0, depth = 0;
        if (hours > 0.1 && i % 6 == 0 && star && e.camera().matrices().project(star->pos, x, y, depth)) live.push_back({hours, x, y, discAt(e.readPixels(), x, y, 12)});
    }
    double off = 0;
    for (const Look& l : live) {
        e.post([&](Engine& g) { g.scrubTo(l.hours); });
        v.frames(4);
        CHECK_NEAR(e.frameClock().hours, l.hours, 1e-6);
        const Spot again = discAt(e.readPixels(), l.x, l.y, 12);
        std::printf("    %.4f h: named at %.2f %.2f, live at %.2f %.2f, played back at %.2f %.2f\n", l.hours, l.x, l.y, l.disc.x, l.disc.y, again.x, again.y);
        off = std::max(off, std::hypot(again.x - l.disc.x, again.y - l.disc.y));
    }
    std::printf("    a picture goes on by %.5f to %.5f h, and played back the star is %.2f dots from where it was\n", least, most, off);
    CHECK(live.size() > 6);
    CHECK(least > 0.99 * 0.2 / 60 && most < 1.01 * 0.2 / 60);
    CHECK_LT(off, 0.4);
    CHECK(e.device().validationErrors() == 0);
}

// Who rides along with a planet is so near to it that its own trail bends wherever it is not where the recorded moments have it.
TEST("space/live, a planet is right where it is played back, also when a black hole pulls it hard") {
    View v(4096, {{BodyType::Hole, 1e5f}, {BodyType::Star, 1.0f, 0.3f, {0, 120.0f, 0}, {-12.0f, 3.0f, 0}},
                  {BodyType::Planet, 8.0f, 0.3f, {60.0f, 20.0f, 0}, {-45.0f, -28.0f, 0}}});
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(20);
    e.post([](Engine& g) { g.start(); });
    struct Look { double time; Vec3f at; };
    std::vector<Look> live;
    float radius = 0;
    for (int i = 0; i < 2000 && e.frameClock().hours < 0.2; ++i) {
        e.frame(v.now += 1.0 / 60);
        const SceneBody* planet = e.scene().find(3);
        if (!planet || e.scene().time <= 0) continue;
        radius = planet->radius;
        live.push_back({e.scene().time, planet->pos});
    }
    e.waitForAnalysis();
    double off = 0;
    for (const Look& l : live) {
        e.post([&](Engine& g) { g.scrubTo(l.time * units::hours(1.0)); });
        v.frames(1);
        const SceneBody* planet = e.scene().find(3);
        if (!planet) continue;
        CHECK_NEAR(e.scene().time, l.time, 1e-6);
        off = std::max(off, double(length(planet->pos - l.at) / radius));
    }
    std::printf("    in %zu pictures it is at most %.3f of its radii from where it is played back\n", live.size(), off);
    CHECK(live.size() > 40);
    CHECK_LT(off, 0.2);
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/what is blown apart is told and framed live as the player does it") {
    View v(4096, {{BodyType::Star, 1.0f, 0.3f, {-1.9f, 0, 0}, {1.65f, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {1.9f, 0, 0}, {-1.65f, 0, 0}}});
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(50);
    e.post([](Engine& g) { g.start(); });
    for (const double hours : {0.5, 0.6, 0.75}) {
        e.post([](Engine& g) { g.resume(); });
        for (int i = 0; i < 4000 && e.frameClock().hours < hours; ++i) v.frames(1);
        e.post([](Engine& g) { g.pause(); });
        v.frames(1);
        e.waitForAnalysis();
        v.rested();
        const Scene live = e.scene();
        const double from = e.camera().pose().distance;
        e.post([](Engine& g) { g.scrubTo(g.frameClock().hours); });
        v.rested();
        const Scene& played = e.scene();
        std::printf("    %.3f h: live %zu bodies in %.2f Sun radii, seen from %.2f; played back %zu in %.2f, from %.2f\n", units::hours(live.time),
                    live.bodies.size(), live.extent, from, played.bodies.size(), played.extent, e.camera().pose().distance);
        CHECK_NEAR(played.time, live.time, 1e-6);
        CHECK_NEAR(played.extent, live.extent, 0.01 * live.extent);
        CHECK_NEAR(e.camera().pose().distance, from, 0.01 * from);
        CHECK_LT(length(played.middle - live.middle), 0.01 * live.extent);
        CHECK(played.bodies.size() == live.bodies.size() && played.bodies[0].kind == live.bodies[0].kind);
        CHECK_NEAR(played.bodies[0].massLunar, live.bodies[0].massLunar, 1e-6 * live.bodies[0].massLunar);
    }
    // Whoever follows one of the two sees all of it from then on, there is no star left to look at.
    e.post([](Engine& g) { g.scrubTo(0.2), g.track(1); });
    v.frames(20);
    CHECK(e.published().camera == CameraSnap::Track && e.scene().find(1)->radius > 0);
    e.post([](Engine& g) { g.scrubTo(0.75); });
    v.rested();
    std::printf("    followed until it is blown apart, then seen from %.2f\n", e.camera().pose().distance);
    CHECK(e.published().camera == CameraSnap::Auto && e.camera().pose().distance > 25);
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/the picture stands still while two alike stars fall into each other") {
    View v(4096, {{BodyType::Star, 1.0f, 0.3f, {-3.0f, 0, 0}, {1.76f, 0, 0}}, {BodyType::Star, 1.0f, 0.3f, {3.0f, 0, 0}, {-1.76f, 0, 0}}});
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(50);
    e.post([](Engine& g) { g.start(); });
    v.frames(20);
    double most = 0, away = 0;
    Vec3d last = e.camera().pose().target, before = last;
    int pictures = 0;
    for (; pictures < 2000 && e.frameClock().hours < 0.4; ++pictures) {
        e.frame(v.now += 1.0 / 60);
        const CameraPose now = e.camera().pose();
        if (pictures > 1) most = std::max(most, length(now.target - last * 2.0 + before) / now.distance);
        away = std::max(away, length(now.target) / now.distance);
        before = std::exchange(last, now.target);
    }
    std::printf("    %d pictures up to %.3f h: it moved %.3f %% of its distance away, with jolts of %.4f %%\n", pictures, e.frameClock().hours, 100 * away, 100 * most);
    CHECK(e.frameClock().hours >= 0.4 && pictures > 25);
    CHECK_LT(most, 0.001);
    CHECK_LT(away, 0.02);
    CHECK(e.device().validationErrors() == 0);
}

TEST("space/a star and the black hole that tears it are both in the picture when they are closest") {
    // On its way from far off to 10 Sun radii beside it.
    View v(4096, {{BodyType::Hole, 1e5f}, {BodyType::Star, 1.0f, 0.3f, {60.0f, 0, 0}, {-26.6f, 12.0f, 0}}});
    if (!v.ok) return;
    Engine& e = v.engine;
    v.frames(50);
    e.post([](Engine& g) { g.start(); });
    const double whole = std::log(e.camera().pose().distance);  // as it stood before the start
    double closest = 1e9, at = 0, out = 0, jolt = 0, fast = 0, last = 0, widest = 0;
    for (int i = 0; i < 2000 && e.frameClock().hours < 0.6; ++i) {
        e.frame(v.now += 1.0 / 60);
        const CameraMatrices m = e.camera().matrices();
        const double distance = std::log(e.camera().pose().distance);
        const double zoom = i ? distance - last : 0;
        last = distance;
        widest = std::max(widest, std::exp(distance - whole));
        if (i > 60) {  // by then it has left the view of the whole scene
            jolt = std::max(jolt, std::abs(zoom - fast));
        }
        fast = zoom;
        const SceneBody *hole = e.scene().find(1), *star = e.scene().find(2);
        if (!star) break;
        const double d = length(star->pos - hole->pos);
        double beside = 0;  // of the way from the middle of the picture to its upper edge
        for (const SceneBody* b : {hole, star}) {
            float x = 0, y = 0, depth = 0;
            CHECK(m.project(b->pos, x, y, depth));
            beside = std::max(beside, 2.0 * std::hypot(x - 0.5 * kWide, y - 0.5 * kHigh) / kHigh);
        }
        if (d < closest) closest = d, at = e.frameClock().hours;
        if (d < 1.5 * closest) out = std::max(out, beside);
    }
    std::printf("    closest at %.3f h with %.1f Sun radii, both within %.2f of the way to the edge, jolts of the zoom %.2f %%, at most %.2f times as far away as before the start\n",
                at, closest, out, 100 * jolt, widest);
    CHECK(closest < 14);
    CHECK_LT(out, 0.95);
    CHECK_LT(widest, 1.05);
    CHECK_LT(jolt, 0.02);
    CHECK(e.device().validationErrors() == 0);
}

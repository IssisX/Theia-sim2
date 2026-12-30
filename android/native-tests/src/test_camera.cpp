// Framing and labels: the picture has to stay clear of the interface panels, and tags of the planets.
#include <utility>

#include "check.h"
#include "engine/scene.h"

using namespace theia;

namespace {

struct Panels { float width, height, left, top, right, bottom, cornerX, cornerY, namesX = 0, namesY = 0; };

// The screens of a Galaxy Z Fold 6, some with panels folded away, and windows with hardly any room.
constexpr Panels kLayouts[] = {
    {1856, 2160, 0, 0, 0, 0, 0, 0},           {1856, 2160, 472, 194, 588, 450, 1012, 494},
    {1856, 2160, 0, 194, 0, 450, 672, 640},   {2160, 1856, 525, 194, 630, 450, 1064, 494},
    {968, 2376, 0, 194, 152, 690, 546, 480},  {968, 2376, 0, 194, 0, 1600, 0, 0},
    {2160, 1856, 0, 182, 0, 131, 546, 440},   {900, 900, 400, 300, 400, 400, 600, 450},
    {900, 500, 500, 300, 500, 300, 700, 400},
    // With the names of the pages: the cover, the large screen, and his cover, where everything is larger.
    {968, 2376, 0, 0, 0, 1350, 520, 190, 794, 480}, {1856, 2160, 719, 0, 0, 0, 1274, 155, 1671, 745},
    {968, 2376, 0, 0, 0, 1683, 598, 155, 781, 744},
};

Camera cameraFor(const Panels& p, double radius) {
    Camera c;
    c.setViewport(p.width, p.height);
    c.setInsets(p.left, p.top, p.right, p.bottom, p.cornerX, p.cornerY);
    if (p.namesY > 0) c.setNames(p.namesX, p.namesY);
    c.jumpTo({{0.4, -0.2, 0}, c.framingDistance(radius, 1.0), -1.1, 0.45});
    for (int i = 0; i < 200; ++i) c.update(0.05);
    return c;
}

}  // namespace

TEST("camera/the framed sphere stays clear of every panel") {
    const double radius = 3.0;
    for (const Panels& p : kLayouts) {
        const Camera camera = cameraFor(p, radius);
        CHECK(camera.settled());
        const CameraMatrices m = camera.matrices();
        const bool room = p.width - p.left - p.right > 0 && p.height - p.top - p.bottom > 0;
        // Its outline, seen from the eye, is a circle of half angle asin(radius / distance).
        const double d = camera.pose().distance, outline = radius / std::sqrt(1 - radius * radius / (d * d));
        for (int i = 0; i < 64; ++i) {
            const float a = float(2 * kPi * i / 64);
            const Vec3f at = toFloat(camera.pose().target) + (m.right * std::cos(a) + m.up * std::sin(a)) * float(outline);
            float x, y, depth;
            CHECK(m.project(at, x, y, depth));
            CHECK(std::isfinite(x) && std::isfinite(y));
            if (!room) continue;
            CHECK(x > p.left - 1 && x < p.width - p.right + 1 && y > p.top - 1 && y < p.height - p.bottom + 1);
            CHECK(x > p.cornerX - 1 || y > p.cornerY - 1);
            if (p.namesY > 0) CHECK(x < p.namesX + 1 || y > p.namesY - 1);
        }
    }
    // Without a corner panel nothing is given away: the circle touches the nearer edges.
    const CameraMatrices all = cameraFor(kLayouts[0], radius).matrices();
    CHECK_NEAR(all.offsetX, 0.0, 1e-3);
    CHECK_NEAR(all.offsetY, 0.0, 1e-3);
    CHECK_NEAR(all.projScale * std::tan(17.0 * kPi / 180.0), 1856.0 / 2160.0, 1e-3);
}

TEST("camera/labels stay out from under the panels") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ScenarioBuilder builder;
    const Staging& staging = builder.stage(ImpactParams{});
    const Scene staged = sceneFromStaging(staging);
    // Bodies all around, some of them behind panels.
    Scene crowded = staged;
    for (uint32_t i = 0; i < 6; ++i) {
        SceneBody b = staged.bodies[1];
        b.id = 3 + i;
        b.kind = i % 2 ? ClumpKind::MoonSeed : ClumpKind::Clump;
        b.ordinal = i / 2 + 1;
        b.radius = 0.2f;
        b.pos = {4.5f * std::cos(float(i)), 4.5f * std::sin(float(i)), 0};
        crowded.bodies.push_back(b);
    }
    for (const Panels& p : kLayouts) {
        if (p.width - p.left - p.right < 300 || p.height - p.top - p.bottom < 300) continue;
        for (double radius : {1.5, 4.0, 9.0})
            for (const Scene* scene : {&staged, static_cast<const Scene*>(&crowded)}) {
                const Camera camera = cameraFor(p, radius);
                DrawList d;
                d.begin(lines.data(), glyphs.data(), camera.matrices(), 2.625f);
                ScenePaint paint{*scene};
                paint.overlays = OVERLAY_LABELS;
                paint.staging = scene == &staged ? &staging : nullptr;
                paintScene(d, paint);
                CHECK(radius < 4.0 || d.glyphCount() > 10);
                for (uint32_t i = 0; i < d.glyphCount(); ++i) {
                    const float x = glyphs[i].rect.x + glyphs[i].rect.z / 2, y = glyphs[i].rect.y + glyphs[i].rect.w / 2;
                    CHECK(x > p.left && x < p.width - p.right && y > p.top && y < p.height - p.bottom);
                }
            }
    }
}

// The cover screen: names of the pages in the top right corner, over the scene.
TEST("camera/name tags stay off the names of the pages") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ScenarioBuilder builder;
    Scene scene = sceneFromStaging(builder.stage(ImpactParams{}));
    const Vec3f earth = scene.earth().pos;
    constexpr float kLeft = 794, kBottom = 480;
    auto lettersOnThem = [&](bool known) {
        std::array<uint8_t, 64> memory{};
        int count = 0;
        for (int step = 0; step < 360; ++step) {
            const float a = float(step) * float(kPi) / 180.0f;
            scene.bodies[1].radius = 0.3f;
            scene.bodies[1].pos = earth + Vec3f{2.4f * std::cos(a), 2.4f * std::sin(a), 0};
            Camera camera = cameraFor({968, 2376, 0, 0, 0, 1350, 520, 190}, 4.0);
            if (known) camera.setNames(kLeft, kBottom);
            DrawList d;
            d.begin(lines.data(), glyphs.data(), camera.matrices(), 2.6f);
            ScenePaint paint{scene};
            paint.overlays = OVERLAY_LABELS;
            paint.labelMemory = &memory;
            paintScene(d, paint);
            for (uint32_t i = 0; i < d.glyphCount(); ++i)
                count += glyphs[i].rect.x + glyphs[i].rect.z > kLeft && glyphs[i].rect.y < kBottom;
        }
        return count;
    };
    const int before = lettersOnThem(false), after = lettersOnThem(true);
    std::printf("    %d letters on them, %d when the engine knows where they are\n", before, after);
    CHECK(before > 20);  // or the test shows nothing; how many there are depends on the processor's rounding
    CHECK_NEAR(after, 0, 0);
}

TEST("camera/name tags do not cover the planets") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ScenarioBuilder builder;
    Scene scene = sceneFromStaging(builder.stage(ImpactParams{}));
    const Vec3f earth = scene.earth().pos;
    std::array<uint8_t, 64> memory{};  // tags keep their place from step to step, like in the app
    int covered = 0, apart = 0;
    for (int step = 0; step < 360; ++step) {
        const float a = float(step) * float(kPi) / 180.0f;
        SceneBody& moon = scene.bodies[1];
        moon.radius = 0.3f;
        moon.pos = earth + Vec3f{2.4f * std::cos(a), 2.4f * std::sin(a), 0};
        const CameraMatrices m = cameraFor(kLayouts[0], 4.0).matrices();
        DrawList d;
        d.begin(lines.data(), glyphs.data(), m, 2.625f);
        ScenePaint paint{scene};
        paint.overlays = OVERLAY_LABELS;
        paint.labelMemory = &memory;
        paintScene(d, paint);
        struct Disc { float x, y, r; } disc[2];
        for (int i = 0; i < 2; ++i) {
            float depth;
            CHECK(m.project(scene.bodies[i].pos, disc[i].x, disc[i].y, depth));
            disc[i].r = scene.bodies[i].radius / m.pixelSize(depth);
        }
        // In front of Earth there is no other place for the smaller body's tag.
        if (std::hypot(disc[1].x - disc[0].x, disc[1].y - disc[0].y) < disc[0].r + disc[1].r) continue;
        ++apart;
        for (const Disc& b : disc)
            for (uint32_t i = 0; i < d.glyphCount(); ++i)
                covered += std::hypot(glyphs[i].rect.x + glyphs[i].rect.z / 2 - b.x, glyphs[i].rect.y + glyphs[i].rect.w / 2 - b.y) < b.r;
    }
    CHECK(apart > 180);
    CHECK_NEAR(covered, 0, 0.5);
}

TEST("camera/no text lies on another one") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ScenarioBuilder builder;
    Scene scene = sceneFromStaging(builder.stage(ImpactParams{}));
    const Vec3f earth = scene.earth().pos;
    std::array<uint8_t, 64> memory{};
    int onto = 0, written = 0, most = 0;
    for (const Panels& p : {kLayouts[0], kLayouts[1]})
        for (double radius : {4.0, 12.0, 40.0})
            for (int step = 0; step < 90; ++step) {
                // Theia between the ring and Earth, and clumps on the ring itself.
                scene.bodies.resize(2);
                for (int i = 0; i < 3; ++i) {
                    SceneBody b = scene.bodies[1];
                    b.id = 3 + i;
                    b.kind = ClumpKind::Clump;
                    b.ordinal = 7 + i;
                    b.radius = 0.2f;
                    const float a = float(step) * 0.07f * float(i + 1) + float(i);
                    b.pos = earth + Vec3f{std::cos(a), std::sin(a), 0} * (2.6f + 0.5f * float(i));
                    scene.bodies.push_back(b);
                }
                DrawList d;
                d.begin(lines.data(), glyphs.data(), cameraFor(p, radius).matrices(), 2.625f);
                ScenePaint paint{scene};
                paint.overlays = OVERLAY_LABELS | OVERLAY_ROCHE | OVERLAY_ESCAPE | OVERLAY_GRID;
                paint.escapeRadius = 1.6f;
                paint.labelMemory = &memory;
                paintScene(d, paint);
                written = int(d.glyphCount());
                most = std::max(most, written);
                for (int i = 0; i < written; ++i)
                    for (int k = i + 1; k < written; ++k) {
                        const auto &a = glyphs[i].rect, &b = glyphs[k].rect;
                        const float across = std::min(a.x + a.z, b.x + b.z) - std::max(a.x, b.x);
                        const float down = std::min(a.y + a.w, b.y + b.w) - std::max(a.y, b.y);
                        onto += across > 0.6f * std::min(a.z, b.z) && down > 0.3f * std::min(a.w, b.w);
                    }
            }
    std::printf("    %d letters on others, at most %d in a picture\n", onto, most);
    CHECK(most > 80);
    CHECK_NEAR(onto, 0, 0);
}

TEST("camera/name tags do not lie on the way of the blow") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr float kPx = 2.625f;
    int crossed = 0, seen = 0;
    for (const Panels& p : {kLayouts[0], kLayouts[1], kLayouts[4], kLayouts[6]})
        for (float angle = 0; angle <= 85; angle += 5)
            for (double turn : {-1.1, 0.0, 0.8, 2.4}) {
                ImpactParams impact;
                impact.angleDeg = angle;
                ScenarioBuilder builder;
                const Staging& staging = builder.stage(impact);
                const Scene scene = sceneFromStaging(staging);
                Camera camera = cameraFor(p, 4.0);
                camera.jumpTo({{0.4, -0.2, 0}, camera.framingDistance(4.0, 1.0), turn, 0.45});
                const CameraMatrices m = camera.matrices();
                auto draw = [&](uint32_t overlays) {
                    DrawList d;
                    d.begin(lines.data(), glyphs.data(), m, kPx);
                    ScenePaint paint{scene};
                    paint.overlays = overlays;
                    paint.staging = &staging;
                    paintScene(d, paint);
                    return d.glyphCount();
                };
                const uint32_t others = draw(0), all = draw(OVERLAY_LABELS);  // names come after the numbers of the approach
                const Vec3f dir = normalize(toFloat(staging.impactor.vel - staging.target.vel));
                const Vec3f from = toFloat(staging.impactor.pos) + dir * float(staging.impactor.radius);
                float ax, ay, bx, by, depth;
                CHECK(m.project(from, ax, ay, depth) && m.project(from + dir * 0.8f, bx, by, depth));
                for (uint32_t i = others; i < all; ++i) {
                    const float x = glyphs[i].rect.x + glyphs[i].rect.z / 2, y = glyphs[i].rect.y + glyphs[i].rect.w / 2;
                    const float t = std::clamp(((x - ax) * (bx - ax) + (y - ay) * (by - ay)) / std::max((bx - ax) * (bx - ax) + (by - ay) * (by - ay), 1.0f), 0.0f, 1.0f);
                    crossed += std::hypot(x - ax - t * (bx - ax), y - ay - t * (by - ay)) < 4 * kPx;
                    ++seen;
                }
            }
    std::printf("    %d of %d letters lie on it\n", crossed, seen);
    CHECK(seen > 1000);
    CHECK_NEAR(crossed, 0, 0.5);
}

// Late in a run the recorded moments lie far apart. The way between them is known all the same.
TEST("camera/a trail follows the curve a body flew") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr double kRadius = 5.0, kPeriod = 60.0;
    auto moon = [&](double time) {
        const double a = 2 * kPi * time / kPeriod, speed = 2 * kPi * kRadius / kPeriod;
        Clump c;
        c.id = 2;
        c.kind = ClumpKind::MoonSeed;
        c.radius = 0.2;
        c.pos = {kRadius * std::cos(a), kRadius * std::sin(a), 0};
        c.vel = {-speed * std::sin(a), speed * std::cos(a), 0};
        return c;
    };
    Clump earth;
    earth.id = 1;
    earth.kind = ClumpKind::Earth;
    earth.radius = 1;
    Recorder history;
    history.reset(1, {4096, {}, 0}, 3.0);
    const std::vector<uint32_t> words(SNAPSHOT_WORDS);
    for (double time : {0.0, 3.0, 6.0, 9.0, 9.5, 12.0, 15.0, 18.0}) {  // one of them kept for a bookmark
        history.append(time, {}, words.data());
        Snapshot& s = *history.find(history.back().serial);
        s.clumps = {earth, moon(time)};
        s.analyzed = true;
    }
    const CameraMatrices m = cameraFor(kLayouts[0], 6.0).matrices();
    for (double time : {16.5, 18.0}) {
        const Scene scene = sceneFromRecording(history, time);
        DrawList d;
        d.begin(lines.data(), glyphs.data(), m, 2.625f);
        ScenePaint paint{scene};
        paint.overlays = OVERLAY_TRAILS;
        paint.history = &history;
        paintScene(d, paint);
        const uint32_t n = d.lineCount();
        CHECK(n > 20);
        double off = 0, turn = 0;
        int apart = 0, darker = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const gpu::LineSegment& l = lines[i];
            off = std::max({off, std::abs(std::hypot(l.a.x, l.a.y) - kRadius), std::abs(std::hypot(l.b.x, l.b.y) - kRadius)});
            darker += l.colorB.w <= l.colorA.w;
            CHECK_NEAR(l.extra.w, (i > 0 ? 1 : 0) + (i + 1 < n ? 2 : 0), 0);  // shares its corners with its neighbors
            if (i == 0) continue;
            const gpu::LineSegment& before = lines[i - 1];
            apart += before.b.x != l.a.x || before.b.y != l.a.y || before.colorB.w != l.colorA.w;
            const Vec3f u = normalize(Vec3f{before.b.x - before.a.x, before.b.y - before.a.y, 0}),
                        v = normalize(Vec3f{l.b.x - l.a.x, l.b.y - l.a.y, 0});
            turn = std::max(turn, std::acos(std::clamp(double(dot(u, v)), -1.0, 1.0)) * 180 / kPi);
        }
        const Vec3d now = moon(time).pos;
        std::printf("    %u lines, at most %.4f off the orbit, corners of %.1f degrees\n", n, off, turn);
        CHECK_NEAR(off, 0, 0.01);
        CHECK_NEAR(turn, 0, 3.0);
        CHECK_NEAR(apart, 0, 0);
        CHECK_NEAR(darker, 0, 0);
        CHECK_NEAR(lines[n - 1].b.x, now.x, 0.01);
        CHECK_NEAR(lines[n - 1].b.y, now.y, 0.01);
    }
}

namespace {

Camera onGround(const Vec3d& place, const Vec3d& ahead) {
    Camera c = cameraFor(kLayouts[0], 3.0);
    c.setPlanet({0.4, -0.2, 0});
    c.land(place, ahead);
    c.ground().setGround(1.0, {});
    return c;
}

}  // namespace

TEST("camera/the way to the ground and back leads around Earth, and nothing tilts there") {
    const Vec3d center{0.4, -0.2, 0};
    for (const Vec3d& place : {Vec3d{1, 0, 0}, Vec3d{-1, 0.2, 0.1}, Vec3d{0, 0, -1}, Vec3d{0.3, -0.8, 0.5}, Vec3d{0, 1, 0}}) {
        Camera c = onGround(place, {0, 0, 1});
        for (int leg = 0; leg < 2; ++leg) {
            Vec3f last = c.matrices().forward;
            for (int i = 0; i < 400; ++i) {
                c.update(1.0 / 120);
                const CameraMatrices m = c.matrices();
                CHECK(length(toDouble(m.eye) - center) > 1.03);
                CHECK_NEAR(length(m.forward), 1.0, 1e-4);
                CHECK_NEAR(length(m.up), 1.0, 1e-4);
                CHECK_NEAR(dot(m.up, m.forward), 0.0, 1e-4);
                CHECK(dot(last, m.forward) > 0.98);  // no jump
                last = m.forward;
            }
            CHECK(c.settled());
            CHECK_NEAR(c.flight(), leg == 0 ? 1.0 : 0.0, 1e-9);
            if (leg == 0) {
                CHECK_NEAR(length(toDouble(c.matrices().eye) - center), 1.05, 1e-3);
                CHECK_NEAR(dot(toDouble(c.matrices().right), normalize(place)), 0.0, 1e-5);  // the horizon is level
            }
            c.leaveGround();
        }
    }
}

TEST("camera/a night among the stars leaves nothing behind for the next ground") {
    const Vec3d center{0.4, -0.2, 0}, place{0.3, -0.8, 0.5};
    Camera c = onGround(place, {0, 0, 1});
    for (int i = 0; i < 400; ++i) c.update(1.0 / 60);
    const Vec3f stood = c.matrices().eye;
    c.landAmongStars({0, 0, 1}, {1, 0, 0});
    CHECK(c.ground().amongStars() && c.ground().buried() == 0);
    for (int i = 0; i < 400; ++i) c.update(1.0 / 60);
    CHECK(c.settled());
    CHECK_NEAR(length(toDouble(c.matrices().eye) - center), 0, 1e-6);  // Earth is a point there
    c.cutFromGround();
    CHECK(c.flight() == 0 && !c.grounded());
    CHECK(length(toDouble(c.matrices().eye) - center) > 1.5);
    c.land(place, {0, 0, 1});
    CHECK(c.ground().buried() == 0);
    for (int i = 0; i < 400; ++i) c.update(1.0 / 60);
    CHECK(c.settled());
    CHECK_NEAR(length(c.matrices().eye - stood), 0, 1e-5);
}

TEST("camera/shadows fall away from the sun that lights the picture") {
    Camera c = onGround({0.3, -0.8, 0.5}, {0, 0, 1});
    c.leaveGround();
    for (int i = 0; i < 400; ++i) {
        c.update(1.0 / 120);
        const CameraMatrices m = c.matrices();
        for (float night : {0.0f, 0.5f, 1.0f})
            for (float ground : {0.0f, float(c.flight()), 1.0f})
                for (bool still : {false, true}) {
                    const Sunlight s = sunlight(m, {0.2f, 0.7f, -0.1f}, ground, night * (1 - ground), still);
                    for (const Vec3f& v : {s.from, s.right, s.up}) CHECK_NEAR(length(v), 1.0, 1e-5);
                    CHECK_NEAR(dot(s.from, s.right), 0.0, 1e-5);
                    CHECK_NEAR(dot(s.from, s.up), 0.0, 1e-5);
                    CHECK_NEAR(dot(s.right, s.up), 0.0, 1e-5);
                    if (still && ground == 0) CHECK_NEAR(dot(s.from, sunlight(m, {}, 0, 0, true).from), 1.0, 1e-5);
                }
    }
    CHECK(c.flight() == 0);
}

TEST("camera/on the ground the picture sticks to the finger, two fingers walk, and the rock carries the eye") {
    Camera c = onGround({0, 0, 1}, {1, 0, 0});
    auto rest = [&] { for (int i = 0; i < 300; ++i) c.update(0.02); };
    rest();
    const CameraMatrices before = c.matrices();
    const Vec3f seen = before.eye + before.rayThrough(900, 1000) * 5.0f;
    c.orbit(60, 25);
    rest();
    float x, y, depth;
    CHECK(c.matrices().project(seen, x, y, depth));
    CHECK_NEAR(x, 960, 6);
    CHECK_NEAR(y, 1025, 6);

    c.orbit(0, 5000);  // never over the head
    rest();
    CHECK(dot(c.matrices().up, Vec3f{0, 0, 1}) > 0);
    c.orbit(0, -5000);
    rest();
    CHECK(dot(c.matrices().up, Vec3f{0, 0, 1}) > 0);

    c = onGround({0, 0, 1}, {1, 0, 0});
    rest();
    c.pan(0, 185);  // a tenth of the screen's width, pulled closer
    CHECK_NEAR(c.ground().place().x, 0.1, 0.01);
    CHECK_NEAR(c.ground().place().y, 0.0, 1e-9);

    // A quarter turn with the ground and back again.
    c = onGround({1, 0, 0}, {0, 1, 0});
    for (int way = 1; way >= -1; way -= 2)
        for (int i = 0; i < 2000; ++i) {
            const Vec3d p = c.ground().place();
            c.ground().setGround(1.0, Vec3d{-p.y, p.x, 0} * 0.5);
            c.ground().ride(way * kPi / 2000);
            if (way > 0 && i == 1999) CHECK_NEAR(p.y, 1.0, 0.01);
        }
    CHECK_NEAR(c.ground().place().x, 1.0, 0.01);
}

TEST("camera/the texts of a scene cover no star, no line and not each other") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr float kPx = 2.625f;
    const PlacedBody hole{BodyType::Hole, 1e5f}, giant{BodyType::Hole, 1e7f};
    // A star that is torn, one that falls in, a small one that hits a large one, two of a size, and Earth next to a hole.
    const std::vector<PlacedBody> scenes[] = {
        {hole, {BodyType::Star, 1, 0.3f, {92.8f, 0, 0}, {-1.38f, 7.65f, 0}}},
        {giant, {BodyType::Star, 1, 0.3f, {430, 0, 0}, {-107, 20, 0}}},
        {{BodyType::Star, 10}, {BodyType::Star, 1, 0.3f, {15, 0, 0}, {-0.6f, 0.03f, 0}}},
        {{BodyType::Star, 1}, {BodyType::Star, 1, 0.3f, {6, 0, 0}, {-0.41f, 0.02f, 0}}},
        {{BodyType::Hole, 9.551e-4f}, {BodyType::Planet, 1, 0.3f, {14, 0, 0}, {-5.5f, 3.6f, 0}}}};
    for (const std::vector<PlacedBody>& bodies : scenes) {
        int covered = 0, onto = 0, written = 0, texts = 0;
        ImpactParams params;
        params.particleCount = 4000;
        params.bodies = bodies;
        ScenarioBuilder builder;
        const Staging& staging = builder.stage(params);
        const Scene scene = mixedFromStaging(staging, 0);
        CHECK(scene.mixed && scene.bodies.size() == 2);
        const float across = length(scene.bodies[1].pos - scene.bodies[0].pos);
        for (const Panels& p : {kLayouts[0], kLayouts[1], kLayouts[4], kLayouts[6]})
            for (int step = 0; step < 24; ++step) {
                Camera camera = cameraFor(p, 1.0);
                camera.setMost(1e5);
                camera.jumpTo({toDouble((scene.bodies[0].pos + scene.bodies[1].pos) * 0.5f), camera.framingDistance(0.75 * across, 1.0), 0.26 * step, 0.45});
                const CameraMatrices m = camera.matrices();
                auto draw = [&](uint32_t overlays) {
                    DrawList d;
                    d.begin(lines.data(), glyphs.data(), m, kPx);
                    ScenePaint paint{scene};
                    paint.overlays = overlays;
                    paint.staging = &staging;
                    paintScene(d, paint);
                    return int(d.glyphCount());
                };
                const int others = draw(0);  // names come after what is said about the meeting
                written = draw(OVERLAY_LABELS);
                texts += written > 35 && others > 15;
                struct Disc { float x, y, r; } disc[2];
                for (int k = 0; k < 2; ++k) {
                    float depth;
                    CHECK(m.project(scene.bodies[size_t(k)].pos, disc[k].x, disc[k].y, depth));
                    disc[k].r = scene.bodies[size_t(k)].radius / m.pixelSize(depth);
                }
                // In front of a large star there is no other place for a small one's name.
                const bool apart = std::hypot(disc[1].x - disc[0].x, disc[1].y - disc[0].y) > disc[0].r + disc[1].r;
                for (int i = 0; i < written; ++i) {
                    const auto& a = glyphs[i].rect;
                    for (int k = 0; k < 2; ++k)
                        covered += scene.bodies[size_t(k)].kind == ClumpKind::Star && (apart || i < others) &&
                                   std::hypot(a.x + a.z / 2 - disc[k].x, a.y + a.w / 2 - disc[k].y) < disc[k].r;
                    for (int k = i + 1; k < written; ++k) {
                        const auto& b = glyphs[k].rect;
                        onto += std::min(a.x + a.z, b.x + b.z) - std::max(a.x, b.x) > 0.6f * std::min(a.z, b.z) &&
                                std::min(a.y + a.w, b.y + b.w) - std::max(a.y, b.y) > 0.3f * std::min(a.w, b.w);
                    }
                }
            }
        std::printf("    %d pictures with all their texts, %d letters on a star, %d on others\n", texts, covered, onto);
        CHECK(texts > 80);
        CHECK_NEAR(covered, 0, 0.5);
        CHECK_NEAR(onto, 0, 0.5);
    }
}

// Scenes of five to eight bodies.
namespace {
using enum BodyType;
const std::vector<PlacedBody> kCrowded[] = {
    {{Hole, 4.3e6f, 0.3f, {-190, 0, 0}, {0, -40.82f, 0}}, {Hole, 4.3e6f, 0.3f, {190, 0, 0}, {0, 40.82f, 0}},
     {Star, 10, 0.3f, {-430, -330, 30}, {33, 33, 0}}, {Star, 14, 0.3f, {60, 620, 20}, {14, -62, 0}}, {Star, 0.6f, 0.3f, {324, -600, 54}, {11.4f, 57.2f, 0}}},
    {{Hole, 4.3e6f}, {Star, 14, 0.3f, {315.3f, 97.5f, 0}, {-12.8f, 41.4f, 0}}, {Star, 5, 0.3f, {73.2f, 321.8f, 0}, {-42.2f, 9.6f, 0}},
     {Star, 14, 0.3f, {-242.1f, 224.3f, 0}, {-29.4f, -31.8f, 0}}, {Star, 5, 0.3f, {-315.3f, -97.5f, 0}, {12.8f, -41.4f, 0}},
     {Star, 14, 0.3f, {-73.2f, -321.8f, 0}, {42.2f, -9.6f, 0}}, {Star, 5, 0.3f, {242.1f, -224.3f, 0}, {29.4f, 31.8f, 0}}},
    {{Star, 1.6f, 0.3f, {0.4f, 0.08f, -0.1f}}, {Star, 1, 0.3f, {5.1f, 0.88f, 0.5f}, {0, 0.12f, 0}}, {Star, 0.7f, 0.3f, {-1.4f, 5.08f, -0.6f}, {-0.12f, 0, 0}},
     {Star, 1.2f, 0.3f, {-5.1f, -0.92f, 0.2f}, {0, -0.12f, 0}}, {Star, 0.5f, 0.3f, {2.7f, -4.72f, -0.9f}, {0.12f, 0, 0.05f}},
     {Star, 0.8f, 0.3f, {-3.5f, -5.52f, 0.6f}, {0.1f, -0.1f, 0}}, {Star, 0.6f, 0.3f, {4.7f, 5.48f, -0.3f}, {-0.1f, 0.1f, 0}}},
    {{Planet, 1, 0.3f, {0.1f, -0.52f, -0.07f}}, {Planet, 0.06f, 0.3f, {2.6f, 0.28f, 0.53f}, {-0.87f, 0.15f, -0.17f}},
     {Planet, 0.1f, 0.3f, {-3.1f, -2.12f, 0.83f}, {0.7f, 0.17f, -0.16f}}, {Planet, 0.05f, 0.3f, {1.3f, -4.92f, -1.07f}, {-0.39f, 0.67f, 0.16f}},
     {Planet, 0.12f, 0.3f, {-3.3f, 3.38f, -0.87f}, {0.26f, -0.53f, 0.11f}}, {Planet, 0.08f, 0.3f, {6.1f, -2.72f, 1.43f}, {-0.6f, 0.12f, -0.13f}},
     {Planet, 0.15f, 0.3f, {2.3f, 6.28f, 0.43f}, {-0.07f, -0.6f, -0.04f}}, {Planet, 0.06f, 0.3f, {-7.5f, -2.92f, -1.07f}, {0.58f, 0.09f, 0.08f}}}};

// How many letters lie on a dashed line of the scene as it is drawn, each time one does, or nearer to one than `within` of their
// height.
int lettersOnLines(std::span<const gpu::LineSegment> lines, std::span<const gpu::Glyph> glyphs, const CameraMatrices& m, float within = 0.3f) {
    int struck = 0;
    for (const gpu::LineSegment& l : lines) {
        const Vec3f a{l.a.x, l.a.y, l.a.z}, b{l.b.x, l.b.y, l.b.z};
        const float da = dot(a - m.eye, m.forward), db = dot(b - m.eye, m.forward);
        if (l.b.w <= 0 || std::max(da, db) < m.nearest) continue;
        float ax, ay, bx, by, depth;
        if (!m.onDisplay(da < m.nearest ? lerp(a, b, (m.nearest - da) / (db - da)) : a, ax, ay, depth) ||
            !m.onDisplay(db < m.nearest ? lerp(b, a, (m.nearest - db) / (da - db)) : b, bx, by, depth)) continue;
        const Vec3f to{bx - ax, by - ay, 0};
        for (const gpu::Glyph& c : glyphs) {
            const Vec3f off{c.rect.x + 0.5f * c.rect.z - ax, c.rect.y + 0.5f * c.rect.w - ay, 0};
            struck += length(off - to * std::clamp(dot(off, to) / std::max(dot(to, to), 1e-6f), 0.0f, 1.0f)) < within * c.rect.w;
        }
    }
    return struck;
}

// Whether a line to a name goes through a text, or two of them across each other, and how many letters are on a body or on others.
struct InTheWay {
    bool through = false, across = false;
    int covered = 0;
};
InTheWay inTheWay(std::span<const gpu::LineSegment> lines, std::span<const gpu::Glyph> glyphs, const Scene& scene, const CameraMatrices& m) {
    InTheWay n;
    struct Line { float ax, ay, bx, by; };
    std::vector<Line> leaders;
    for (const gpu::LineSegment& l : lines)
        if (l.extra.x > 0) leaders.push_back({l.a.x, l.a.y, l.b.x, l.b.y});
    const auto side = [](const Line& l, float x, float y) { return (l.bx - l.ax) * (y - l.ay) - (l.by - l.ay) * (x - l.ax); };
    const auto cross = [&](const Line& a, const Line& b) {
        return side(a, b.ax, b.ay) * side(a, b.bx, b.by) < 0 && side(b, a.ax, a.ay) * side(b, a.bx, a.by) < 0;
    };
    for (size_t i = 0; i < leaders.size(); ++i) {
        for (size_t k = 0; k < i; ++k) n.across |= cross(leaders[i], leaders[k]);
        for (const gpu::Glyph& g : glyphs) {
            const auto& r = g.rect;
            const float x0 = r.x + 0.3f * r.z, y0 = r.y + 0.3f * r.w, x1 = r.x + 0.7f * r.z, y1 = r.y + 0.7f * r.w;
            n.through |= cross(leaders[i], {x0, y0, x1, y1}) || cross(leaders[i], {x0, y1, x1, y0});
        }
    }
    for (size_t i = 0; i < glyphs.size(); ++i) {
        const auto& a = glyphs[i].rect;
        for (const SceneBody& b : scene.bodies) {
            float x, y, depth;
            if (m.project(b.pos, x, y, depth)) n.covered += std::hypot(a.x + a.z / 2 - x, a.y + a.w / 2 - y) < b.radius / m.pixelSize(depth);
        }
        for (size_t k = i + 1; k < glyphs.size(); ++k) {
            const auto& b = glyphs[k].rect;
            n.covered += std::min(a.x + a.z, b.x + b.z) - std::max(a.x, b.x) > 0.6f * std::min(a.z, b.z) &&
                         std::min(a.y + a.w, b.y + b.w) - std::max(a.y, b.y) > 0.3f * std::min(a.w, b.w);
        }
    }
    return n;
}
}  // namespace

// Many bodies, how they are going to move, who meets whom, and the page of the scene builder beside them: there is not much room
// left. Once around, on the large screen and on the cover.
TEST("camera/names that have little room make room for each other, and stay where they are") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr int kTurn = 720;
    int pictures = 0, through = 0, crossing = 0, covered = 0, missing = 0, moves = 0, back = 0;
    for (const std::vector<PlacedBody>& bodies : kCrowded) {
        ImpactParams params;
        params.particleCount = 4000;
        params.bodies = bodies;
        ScenarioBuilder builder;
        const Staging& staging = builder.stage(params);
        const Scene scene = mixedFromStaging(staging, 0);
        float far = 0;
        for (const SceneBody& b : scene.bodies) far = std::max(far, length(b.pos) + b.radius);
        for (const Panels& p : {kLayouts[10], kLayouts[11]}) {
            std::array<uint8_t, 64> memory{}, last{}, before{};
            uint32_t least = 1000000, most = 0;
            for (int step = 0; step < kTurn; ++step) {
                Camera camera = cameraFor(p, 1.0);
                camera.setMost(1e5);
                camera.jumpTo({{}, camera.framingDistance(far, 1.0), 2 * kPi * step / kTurn, 0.45});
                const CameraMatrices m = camera.matrices();
                const auto draw = [&](uint32_t overlays) {
                    DrawList d;
                    d.begin(lines.data(), glyphs.data(), m, 3.1f);
                    ScenePaint paint{scene};
                    paint.overlays = overlays;
                    paint.staging = &staging;
                    paint.building = true;
                    paint.labelMemory = &memory;
                    paintScene(d, paint);
                    return std::pair(d.lineCount(), d.glyphCount());
                };
                const uint32_t others = draw(0).second;
                const auto [lineCount, letters] = draw(OVERLAY_LABELS);
                least = std::min(least, letters - others);
                most = std::max(most, letters - others);
                for (size_t id = 1; id <= bodies.size(); ++id) {
                    moves += step > 0 && (memory[id] & 15) != (last[id] & 15);
                    back += step > 1 && (memory[id] & 15) != (last[id] & 15) && (memory[id] & 15) == (before[id] & 15);
                }
                before = std::exchange(last, memory);
                ++pictures;
                const InTheWay n = inTheWay(std::span(lines).first(lineCount), std::span(glyphs).first(letters), scene, m);
                through += n.through;
                crossing += n.across;
                covered += n.covered;
            }
            missing += least < most;
        }
    }
    std::printf("    in %d pictures: a line through a text in %d, lines across each other in %d, %d letters on bodies or letters\n", pictures, through,
                crossing, covered);
    std::printf("    %d names change their place %.1f times in a turn, %d times right back\n", 2 * (5 + 7 + 7 + 8), double(moves) / (2 * (5 + 7 + 7 + 8)), back);
    CHECK(through < pictures / 40);
    CHECK(crossing < pictures / 40);
    CHECK(covered == 0);
    CHECK(missing == 0);
    CHECK(moves < 14 * 2 * (5 + 7 + 7 + 8));
    CHECK(back < 10);
}

// While the view turns a name stays for as long as that is good enough, and its line gets long. Strokes of a finger, a rest after each.
TEST("camera/names of a scene go where they fit best once the view rests, and stay there") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr int kStrokes = 9, kPictures = 40;
    double turned = 0, rested = 0, best = 0;  // how long all lines from the names to the bodies are
    int again = 0;
    for (const std::vector<PlacedBody>& bodies : kCrowded) {
        ImpactParams params;
        params.particleCount = 4000;
        params.bodies = bodies;
        ScenarioBuilder builder;
        const Staging& staging = builder.stage(params);
        const Scene scene = mixedFromStaging(staging, 0);
        float far = 0;
        for (const SceneBody& b : scene.bodies) far = std::max(far, length(b.pos) + b.radius);
        for (const Panels& p : {kLayouts[10], kLayouts[11]}) {
            const auto draw = [&](int picture, std::array<uint8_t, 64>& memory, bool tidy) {
                Camera camera = cameraFor(p, 1.0);
                camera.setMost(1e5);
                camera.jumpTo({{}, camera.framingDistance(far, 1.0), 2 * kPi * picture / (kStrokes * kPictures), 0.45});
                DrawList d;
                d.begin(lines.data(), glyphs.data(), camera.matrices(), 3.1f);
                ScenePaint paint{scene};
                paint.overlays = OVERLAY_LABELS;
                paint.staging = &staging;
                paint.building = true;
                paint.labelMemory = &memory;
                paint.tidy = tidy;
                paintScene(d, paint);
                double sum = 0;
                for (uint32_t i = 0; i < d.lineCount(); ++i)
                    if (lines[i].extra.x > 0) sum += std::hypot(lines[i].b.x - lines[i].a.x, lines[i].b.y - lines[i].a.y);
                return sum;
            };
            std::array<uint8_t, 64> memory{};
            for (int stroke = 1; stroke <= kStrokes; ++stroke) {
                const int end = stroke * kPictures;
                for (int k = end - kPictures; k < end; ++k) draw(k, memory, false);
                turned += draw(end, memory, false);
                rested += draw(end, memory, true);
                std::array<uint8_t, 64> none{};
                best += draw(end, none, false);
                const std::array<uint8_t, 64> there = memory;
                draw(end, memory, false);
                draw(end, memory, true);
                again += there != memory;
            }
        }
    }
    std::printf("    lines from names to bodies: %.0f %% of the best when a turn ends, %.0f %% at rest, %d times they move again\n", 100 * turned / best,
                100 * rested / best, again);
    CHECK(turned > 1.05 * best);
    CHECK(rested < 1.08 * best);
    CHECK(again == 0);
}

// The same after a crash: a small world has been blown to pieces that fly off close to one line, seen from afar with both rings
// around what is left. Their names lay across each other's lines, and lines went through their own names.
TEST("camera/names after a crash make room for each other, and all texts keep off the two rings") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ImpactParams params;
    params.totalMass = 0.002f;
    ScenarioBuilder builder;
    Scene scene = sceneFromStaging(builder.stage(params));
    scene.unit = params.unit();
    struct Piece { ClumpKind kind; uint32_t id, ordinal; Vec3f pos; float radius; };
    const SceneBody first = scene.earth();
    scene.bodies.clear();
    for (const Piece& p : {Piece{ClumpKind::Earth, 1, 1, {4.67f, -1.74f, -0.01f}, 1.052f}, {ClumpKind::Escaping, 3, 1, {-32.03f, 10.95f, 0.02f}, 0.419f},
                           {ClumpKind::Escaping, 5, 2, {-26.76f, 7.39f, 0.09f}, 0.263f}, {ClumpKind::Clump, 4, 1, {-1.37f, -4.0f, 0.09f}, 0.263f},
                           {ClumpKind::Escaping, 7, 3, {-19.09f, 2.54f, -0.5f}, 0.211f}, {ClumpKind::Escaping, 9, 4, {-18.55f, 1.68f, -1.79f}, 0.14f},
                           {ClumpKind::Escaping, 8, 5, {-13.89f, -0.91f, 3.46f}, 0.133f}, {ClumpKind::Escaping, 6, 6, {-14.67f, 0.25f, 1.23f}, 0.132f}}) {
        SceneBody b = first;
        b.kind = p.kind, b.id = p.id, b.ordinal = p.ordinal, b.pos = p.pos, b.radius = p.radius;
        scene.bodies.push_back(b);
    }
    const Vec3f earth = scene.earth().pos;
    constexpr float kEscape = 4.4f;
    int pictures = 0, through = 0, across = 0, covered = 0, letters = 0, onRings = 0, rested = 0;
    for (const Panels& p : {kLayouts[2], kLayouts[4], kLayouts[9], kLayouts[10]})
        for (const float far : {33.0f, 15.0f}) {
            std::array<uint8_t, 64> memory{};
            for (int step = 0; step < 360; ++step) {
                Camera camera = cameraFor(p, 1.0);
                camera.setMost(1e5);
                camera.jumpTo({{}, camera.framingDistance(far, 1.0), 2 * kPi * step / 360, 0.45});
                const CameraMatrices m = camera.matrices();
                const auto draw = [&](bool tidy) {
                    DrawList d;
                    d.begin(lines.data(), glyphs.data(), m, p.width > 1000 ? 2.5f : 3.1f);
                    ScenePaint paint{scene};
                    paint.overlays = OVERLAY_LABELS | OVERLAY_ROCHE | OVERLAY_ESCAPE | OVERLAY_GRID;
                    paint.escapeRadius = kEscape;
                    paint.labelMemory = &memory;
                    paint.tidy = tidy;
                    paintScene(d, paint);
                    return std::pair(std::span(lines).first(d.lineCount()), std::span(glyphs).first(d.glyphCount()));
                };
                const auto [drawn, written] = draw(false);
                const InTheWay n = inTheWay(drawn, written, scene, m);
                ++pictures;
                through += n.through;
                across += n.across;
                covered += n.covered;
                letters += int(written.size());
                if (step % 12) continue;
                // The view rests. The outline of the ball is a ring that lies nearer to the eye than its middle.
                const Vec3f away = m.eye - earth, ahead = normalize(away), side = normalize(cross(m.up, ahead)), up = cross(ahead, side);
                const float lean = kEscape / length(away), wide = kEscape * std::sqrt(1 - lean * lean);
                const auto still = draw(true).second;
                rested += int(still.size());
                for (const gpu::Glyph& g : still) {
                    bool on = false;
                    for (int k = 0; k < 720 && !on; ++k) {
                        const float a = float(k) * float(kPi) / 360;
                        for (const Vec3f& at : {earth + ahead * (kEscape * lean) + (side * std::cos(a) + up * std::sin(a)) * wide,
                                                earth + Vec3f{std::cos(a), std::sin(a), 0} * scene.roche}) {
                            float x, y, depth;
                            on |= m.project(at, x, y, depth) && std::abs(x - g.rect.x - g.rect.z / 2) < 0.3f * g.rect.z &&
                                  std::abs(y - g.rect.y - g.rect.w / 2) < 0.3f * g.rect.w;
                        }
                    }
                    onRings += on;
                }
            }
        }
    std::printf("    in %d pictures: a line through a text in %d, lines across each other in %d, %d of %d letters on bodies or letters\n", pictures, through,
                across, covered, letters);
    std::printf("    at rest %d of %d letters on a ring\n", onRings, rested);
    CHECK(letters > 60 * pictures);
    CHECK(through < pictures / 40);
    CHECK(across < pictures / 40);
    CHECK(covered == 0);
    CHECK(onRings < rested / 200);
}

// What is told before START stands close to what it is about. Only the arrow that ends on Earth has its text there.
TEST("camera/the numbers of a crash that is to come lie on no planet and on no line") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    int pictures = 0, letters = 0, covered = 0, struck = 0;
    for (const Panels& p : {kLayouts[2], kLayouts[4], kLayouts[9], kLayouts[10]})
        for (const float angle : {0.0f, 20.0f, 45.0f, 60.0f, 80.0f}) {
            ImpactParams params;
            params.angleDeg = angle;
            ScenarioBuilder builder;
            const Staging& staging = builder.stage(params);
            const Scene scene = sceneFromStaging(staging);
            std::array<uint8_t, 64> memory{};
            for (int step = 0; step < 72; ++step) {
                Camera camera = cameraFor(p, 4.0);
                camera.jumpTo({{0.4, -0.2, 0}, camera.framingDistance(4.0, 1.0), 2 * kPi * step / 72, 0.45});
                const CameraMatrices m = camera.matrices();
                DrawList d;
                d.begin(lines.data(), glyphs.data(), m, p.width > 1000 ? 2.5f : 3.1f);
                ScenePaint paint{scene};
                paint.overlays = OVERLAY_LABELS;
                paint.staging = &staging;
                paint.labelMemory = &memory;
                paint.tidy = true;
                paintScene(d, paint);
                const std::span written = std::span(glyphs).first(d.glyphCount());
                ++pictures;
                letters += int(written.size());
                covered += inTheWay(std::span(lines).first(d.lineCount()), written, scene, m).covered;
                struck += lettersOnLines(std::span(lines).first(d.lineCount()), written, m);
            }
        }
    std::printf("    in %d pictures %d of %d letters on a planet or on others, %d times one on a line\n", pictures, covered, letters, struck);
    CHECK(letters > 30 * pictures);
    CHECK(covered < letters / 100);
    CHECK(struck < letters / 100);
}

// It does not run across the face of its body, and a way without any length would still be drawn, as a speck as wide as its line.
TEST("camera/a way ahead begins where it leaves the body, and who stays in place has none") {
    using enum BodyType;
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    // How many lines there are, and how near to the first body the nearest of them begins, in its radii.
    const auto ways = [&](std::vector<PlacedBody> bodies) {
        ImpactParams params;
        params.particleCount = 4000;
        params.bodies = std::move(bodies);
        ScenarioBuilder builder;
        const Staging& staging = builder.stage(params);
        const Scene scene = mixedFromStaging(staging, 0);
        Camera camera = cameraFor(kLayouts[10], 1.0);
        camera.setMost(1e5);
        camera.jumpTo({{}, camera.framingDistance(9, 1.0), 0.3, 0.45});
        DrawList d;
        d.begin(lines.data(), glyphs.data(), camera.matrices(), 3.1f);
        ScenePaint paint{scene};
        paint.staging = &staging;
        paintScene(d, paint);
        float nearest = 1e9f;
        for (uint32_t i = 0; i < d.lineCount(); ++i)
            if (lines[i].extra.x == 0)
                nearest = std::min(nearest, length(Vec3f{lines[i].a.x, lines[i].a.y, lines[i].a.z} - scene.bodies[0].pos) / scene.bodies[0].radius);
        return std::pair(d.lineCount(), nearest);
    };
    const auto alone = ways({{Star, 0.3f}}), planet = ways({{Star, 1}, {Planet, 1, 0.3f, {6, 0, 0}, {0, 0.41f, 0}}}),
               stars = ways({{Star, 1}, {Star, 1, 0.3f, {6, 0, 0}, {0, 0.41f, 0}}});
    std::printf("    a star alone: %u lines; with a planet: %u, the nearest at %.2f radii; with a second star: %u, the nearest at %.2f\n", alone.first,
                planet.first, planet.second, stars.first, stars.second);
    CHECK(alone.first == 0);
    CHECK(planet.first > 20 && planet.second > 3);
    CHECK(stars.first > 40 && stars.second > 1.05f && stars.second < 1.6f);
}

// Also when one looks nearly along it: then much of it lies within the little ring around the planet.
TEST("camera/a way ahead begins outside of the ring around a planet, from wherever one looks at it") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr float kPx = 3.1f;
    ImpactParams params;
    params.particleCount = 4000;
    params.bodies = {{BodyType::Star, 1}, {BodyType::Planet, 1, 0.3f, {6, 0, 0}, {0, 0.41f, 0}}};
    ScenarioBuilder builder;
    const Staging& staging = builder.stage(params);
    const Scene scene = mixedFromStaging(staging, 0);
    ScenePaint paint{scene};
    paint.staging = &staging;
    const Vec3f planet = scene.bodies[1].pos;
    const float radius = scene.bodies[1].radius;
    // From far away its ring is 6 dp wide. From close by the way ahead passes the eye, or even begins behind it.
    for (const bool close : {false, true}) {
        float nearest = 1e9f, least = 1e9f;
        for (int k = 0; k < 36; ++k) {
            Camera camera = cameraFor(kLayouts[10], 1.0);
            camera.setMost(1e5);
            camera.setLeast(close ? 2 * radius : 0.6);
            camera.jumpTo({close ? toDouble(planet) : Vec3d{}, close ? 6.0 * radius : camera.framingDistance(9, 1.0), k * kPi / 18, 0.1});
            const CameraMatrices m = camera.matrices();
            DrawList d;
            d.begin(lines.data(), glyphs.data(), m, kPx);
            paintScene(d, paint);
            float x, y, x0, y0, depth;
            if (!m.project(planet, x, y, depth)) continue;
            const float wide = std::max(radius / m.pixelSize(depth) / kPx, 5.0f);
            for (uint32_t i = 0; i < d.lineCount(); ++i) {
                if (lines[i].extra.x != 0) continue;
                const Vec3f a{lines[i].a.x, lines[i].a.y, lines[i].a.z}, b{lines[i].b.x, lines[i].b.y, lines[i].b.z};
                for (int j = 0; j <= 100; ++j) {
                    const Vec3f at = a + (b - a) * (float(j) / 100);
                    if (!m.project(at, x0, y0, depth) || (close && length(at - planet) > 1)) continue;  // far behind the planet
                    nearest = std::min(nearest, std::hypot(x0 - x, y0 - y) / kPx - wide);
                }
            }
            least = std::min(least, wide);
        }
        std::printf("    a planet %.1f dp wide: no line nearer to it than %.1f dp\n", 2 * least, nearest);
        CHECK(nearest > 3);
    }
}

// Also straight from above, where no side of the ring is the near one, and from below.
TEST("camera/the text about the ring in which a hole tears stands off that ring, from wherever one looks") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ImpactParams params;
    params.particleCount = 4000;
    params.bodies = {{BodyType::Hole, 1e5f}, {BodyType::Star, 1, 0.3f, {92.8f, 0, 0}, {-1.375f, 7.649f, 0}}};
    ScenarioBuilder builder;
    const Staging& staging = builder.stage(params);
    const Scene scene = mixedFromStaging(staging, 0);
    ScenePaint paint{scene};
    paint.staging = &staging;
    paint.overlays = OVERLAY_LABELS;
    for (const Panels& p : {kLayouts[10], kLayouts[11]}) {
        int pictures = 0, silent = 0, letters = 0, crossed = 0;
        for (const double pitch : {-1.2, -0.5, 0.3, 0.8, 1.3, 1.55})
            for (int k = 0; k < 12; ++k) {
                Camera camera = cameraFor(p, 1.0);
                camera.setMost(1e5);
                camera.jumpTo({{46, 0, 0}, camera.framingDistance(90, 1.0), k * kPi / 6, pitch});
                const CameraMatrices m = camera.matrices();
                DrawList d;
                d.begin(lines.data(), glyphs.data(), m, 3.1f);
                paintScene(d, paint);
                const auto rust = [](const auto& c) { return c.x > 1.6f * c.y && c.y > 1.2f * c.z; };
                const int before = letters;
                for (uint32_t i = 0; i < d.glyphCount(); ++i) {
                    if (!rust(glyphs[i].color)) continue;
                    ++letters;
                    const auto& r = glyphs[i].rect;
                    bool through = false;
                    for (uint32_t l = 0; l < d.lineCount(); ++l) {
                        float ax, ay, bx, by, depth;
                        if (lines[l].extra.x != 0 || !rust(lines[l].colorA) || !m.onDisplay({lines[l].a.x, lines[l].a.y, lines[l].a.z}, ax, ay, depth) ||
                            !m.onDisplay({lines[l].b.x, lines[l].b.y, lines[l].b.z}, bx, by, depth)) continue;
                        for (const float t : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
                            const float x = std::lerp(ax, bx, t), y = std::lerp(ay, by, t);
                            through |= x > r.x && x < r.x + r.z && y > r.y && y < r.y + r.w;
                        }
                    }
                    crossed += through;
                }
                ++pictures;
                silent += letters == before;
            }
        std::printf("    %d of %d letters on the ring in %d pictures, %d without the text\n", crossed, letters, pictures, silent);
        CHECK(letters > 30 * (pictures - silent) && silent < pictures / 10);
        // Beside the open page of his cover there is not always room for two names, the text, the ring and the way.
        CHECK(crossed <= (p.width < 1000 ? 0.1 * letters : 0));
    }
}

// All the hours that are foreseen would be many rounds on top of each other: a scribble.
TEST("camera/the way of a planet that circles leads once around and ends beside its ring") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr float kPx = 3.1f, kFar = 2;
    ImpactParams params;
    params.particleCount = 4000;
    params.bodies = {{BodyType::Star, 1}, {BodyType::Planet, 1, 0.3f, {kFar, 0, 0}, {0, float(std::sqrt(units::kSunMass / kFar)), 0}}};
    ScenarioBuilder builder;
    const Staging& staging = builder.stage(params);
    const Scene scene = mixedFromStaging(staging, 0);
    ScenePaint paint{scene};
    paint.staging = &staging;
    Camera camera = cameraFor(kLayouts[10], 1.0);
    camera.setMost(1e5);
    camera.jumpTo({{}, camera.framingDistance(3, 1.0), 0.3, 1.2});
    DrawList d;
    d.begin(lines.data(), glyphs.data(), camera.matrices(), kPx);
    paintScene(d, paint);
    const Vec3f planet = scene.bodies[1].pos;
    double way = 0, corner = 0;
    float nearest = 1e9f, x, y, x0, y0, depth;
    CHECK(camera.matrices().project(planet, x, y, depth));
    Vec3f last{};
    for (uint32_t i = 0; i < d.lineCount(); ++i) {
        const Vec3f a{lines[i].a.x, lines[i].a.y, lines[i].a.z}, b{lines[i].b.x, lines[i].b.y, lines[i].b.z};
        if (lines[i].extra.x != 0 || length(a) < 1.5f || length(b) < 1.5f) continue;  // the star's own little way
        const Vec3f was = std::exchange(last, b - a);
        if (way > 0) corner = std::max(corner, std::acos(std::clamp(double(dot(was, last) / length(was) / length(last)), -1.0, 1.0)) * 180 / kPi);
        way += length(b - a);
        for (const Vec3f& at : {a, b})
            if (camera.matrices().project(at, x0, y0, depth)) nearest = std::min(nearest, std::hypot(x0 - x, y0 - y) / kPx);
    }
    std::printf("    %.2f times around, corners of %.1f degrees, no nearer to the planet than %.1f dp\n", way / (2 * kPi * kFar), corner, nearest);
    CHECK(way > 0.8 * 2 * kPi * kFar && way < 2 * kPi * kFar);
    CHECK(corner < 9);
    CHECK(nearest > 8);
}

// Two planets that miss each other three times before they touch, and one that nobody meets. All their rounds would be a scribble,
// and without the last one the mark where they meet would be somewhere beside their ways.
TEST("camera/of two planets that meet after many rounds the first and the last one are shown, right up to where they meet") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ImpactParams params;
    params.particleCount = 4000;
    params.bodies = {{BodyType::Star, 1},
                     {BodyType::Planet, 8, 0.3f, {1.4f, 0, 0}, {0, 0.42736621f, 0}},
                     {BodyType::Planet, 8, 0.3f, {-1.01392956f, 1.39555432f, 0}, {-0.28716847f, -0.20864011f, 0}},
                     {BodyType::Planet, 0.1f, 0.3f, {0, -3, 0}, {float(std::sqrt(units::kSunMass / 3)), 0, 0}}};
    ScenarioBuilder builder;
    const Staging& staging = builder.stage(params);
    const Forecast& f = staging.forecast;
    CHECK(std::min(f.first.a, f.first.b) == 1 && std::max(f.first.a, f.first.b) == 2);
    CHECK(f.first.time > 3 * std::max(f.around[1], f.around[2]));
    const Scene scene = mixedFromStaging(staging, 0);
    ScenePaint paint{scene};
    paint.staging = &staging;
    Camera camera = cameraFor(kLayouts[10], 1.0);
    camera.setMost(1e5);
    camera.jumpTo({{}, camera.framingDistance(4, 1.0), 0.3, 1.2});
    DrawList d;
    d.begin(lines.data(), glyphs.data(), camera.matrices(), 3.1f);
    paintScene(d, paint);
    const Vec3f star = scene.bodies[0].pos, mark = toFloat(f.first.at);
    double rounds = 0, aside[3] = {1e9, 1e9, 1e9};
    std::vector<Vec3f> ends;
    Vec3f last{1e9f, 0, 0};
    for (uint32_t i = 0; i < d.lineCount(); ++i) {
        const Vec3f a{lines[i].a.x, lines[i].a.y, lines[i].a.z}, b{lines[i].b.x, lines[i].b.y, lines[i].b.z};
        if (lines[i].extra.x != 0 || length(a - star) < 1.1f || length(b - star) < 1.1f || (length(a - mark) < 0.02f && length(b - mark) < 0.02f)) continue;
        rounds += std::acos(std::clamp(double(dot(normalize(a - star), normalize(b - star))), -1.0, 1.0)) / (2 * kPi);
        if (length(a - last) > 1e-3f) ends.push_back(last);
        last = b;
    }
    ends.push_back(last);
    for (int i : {1, 2}) {
        const Vec3f there = f.way(size_t(i), f.first.time).back();
        for (const Vec3f& end : ends) aside[i] = std::min(aside[i], double(length(end - there)));
    }
    std::printf("    meet after %.1f and %.1f rounds, shown are %.2f of all three, their ends are %.4f and %.4f beside where they meet\n",
                f.first.time / f.around[1], f.first.time / f.around[2], rounds, aside[1], aside[2]);
    CHECK(rounds > 4.5 && rounds < 5.5);
    CHECK(aside[1] < 0.01 && aside[2] < 0.01);
}

// Who rides along with a planet is as near as a few of its radii to an orbit of many thousand. The camera flies around it once.
TEST("camera/the orbit of a followed planet leads right to it, and its name keeps off that and off the trail") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr double kInterval = 0.5, kFar = 40;
    constexpr float kPx = 2.625f;
    const double pace = std::sqrt(units::kSunMass / kFar) / kFar;
    const auto at = [&](double time) {
        std::vector<Clump> two(2);
        two[0].id = 1, two[0].kind = ClumpKind::Star, two[0].radius = 1, two[0].mass = units::kSunMass;
        Clump& c = two[1];
        c.id = 2, c.kind = ClumpKind::Planet, c.radius = 0.0092, c.mass = units::kSunMass / units::kSunEarths;
        c.pos = Vec3d{std::cos(pace * time), std::sin(pace * time), 0} * kFar;
        c.vel = Vec3d{-std::sin(pace * time), std::cos(pace * time), 0} * (kFar * pace);
        return two;
    };
    Recorder history;
    history.reset(1, {4096, {}, 0}, kInterval);
    const std::vector<uint32_t> words(SNAPSHOT_WORDS);
    for (int i = 0; i <= 90; ++i) {
        history.append(kInterval * i, {}, words.data());
        Snapshot& s = *history.find(history.back().serial);
        s.clumps = at(kInterval * i);
        s.outcome.planetMass = units::kSunMass;
        s.analyzed = true;
    }
    Camera camera = cameraFor(kLayouts[0], 1.0);
    camera.setLeast(0.01);
    std::array<uint8_t, 64> memory{};
    int moves = 0, seen = 0, struck = 0, letters = 0;
    double nearest = 1e9, farthest = 0;
    for (int i = 0; i < 400; ++i) {
        Scene scene = sceneFromRecording(history, 30.0 + 0.01 * i);
        scene.mixed = true;
        scene.unit = {units::kStarLength};
        SceneBody& b = scene.bodies[1];
        b.orbit = elementsFromState(toDouble(b.pos - scene.bodies[0].pos), toDouble(b.vel - scene.bodies[0].vel), units::kSunMass);
        camera.jumpTo({toDouble(b.pos), 14.0 * b.radius, kPi / 200 * i, 0.4});
        const CameraMatrices m = camera.matrices();
        DrawList d;
        d.begin(lines.data(), glyphs.data(), m, kPx);
        ScenePaint paint{scene};
        paint.overlays = OVERLAY_TRAILS | OVERLAY_LABELS;
        paint.history = &history;
        paint.trackId = 2;
        paint.labelMemory = &memory;
        const uint8_t was = memory[2];
        paintScene(d, paint);
        moves += i > 0 && memory[2] != was;
        float x0, y0, depth, ax, ay, bx, by;
        CHECK(m.project(b.pos, x0, y0, depth));
        const float ball = b.radius / m.pixelSize(depth);
        double close = 1e9;
        for (uint32_t k = 0; k < d.lineCount(); ++k) {
            const gpu::LineSegment& l = lines[k];
            if (!m.project({l.a.x, l.a.y, l.a.z}, ax, ay, depth) || !m.project({l.b.x, l.b.y, l.b.z}, bx, by, depth)) continue;
            const Vec3f to{bx - ax, by - ay, 0}, from{x0 - ax, y0 - ay, 0};
            const float t = std::clamp(dot(from, to) / std::max(dot(to, to), 1e-6f), 0.0f, 1.0f);
            if (l.b.w > 0) close = std::min(close, double(length(from - to * t) - ball) / kPx);
            if (std::max(l.colorA.w, l.colorB.w) < 0.05f) continue;
            for (uint32_t g = 0; g < d.glyphCount(); ++g) {
                const gpu::Glyph& c = glyphs[g];
                const float mx = c.rect.x + 0.5f * c.rect.z, my = c.rect.y + 0.5f * c.rect.w;
                const Vec3f off{mx - ax, my - ay, 0};
                const float u = std::clamp(dot(off, to) / std::max(dot(to, to), 1e-6f), 0.0f, 1.0f);
                struck += l.extra.x == 0 && length(off - to * u) < 0.3f * c.rect.w;
            }
        }
        letters += int(d.glyphCount());
        if (close > 1e8) continue;
        ++seen;
        nearest = std::min(nearest, close);
        farthest = std::max(farthest, close);
    }
    std::printf("    orbit seen in %d of 400 pictures, %.1f to %.1f dp from the planet, %d of %d letters on a line, the name moves %d times\n",
                seen, nearest, farthest, struck, letters, moves);
    CHECK(seen > 200);
    CHECK(nearest > 1 && farthest < 12);
    CHECK(struck == 0);
    CHECK(moves > 0 && moves < 16);
}

// From close by the way ahead of a star around a giant hole is a gentle bend. Told by every eighth of its points it was far beside that.
TEST("camera/before the start the name of a followed star keeps off the way ahead of it, and the ring's text off the ring") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ImpactParams params;
    params.particleCount = 4000;
    params.bodies = {{BodyType::Hole, 4.3e6f}, {BodyType::Star, 6, 0.3f, {400, 0, 0}, {0, 56.08f, 0}}};
    ScenarioBuilder builder;
    const Staging& staging = builder.stage(params);
    const Scene scene = mixedFromStaging(staging, 0);
    const SceneBody& star = *scene.find(2);
    Camera camera = cameraFor(kLayouts[0], 1.0);
    std::array<uint8_t, 64> memory{};
    int struck = 0, letters = 0, moves = 0;
    for (int i = 0; i < 200; ++i) {
        camera.jumpTo({toDouble(star.pos), 11.0 * star.radius, kPi / 100 * i, 0.4});
        const CameraMatrices m = camera.matrices();
        DrawList d;
        d.begin(lines.data(), glyphs.data(), m, 2.625f);
        ScenePaint paint{scene};
        paint.staging = &staging;
        paint.overlays = OVERLAY_LABELS;
        paint.trackId = 2;
        paint.labelMemory = &memory;
        const uint8_t was = memory[2];
        paintScene(d, paint);
        moves += i > 0 && memory[2] != was;
        letters += int(d.glyphCount());
        struck += lettersOnLines({lines.data(), d.lineCount()}, {glyphs.data(), d.glyphCount()}, m);
    }
    std::printf("    %d of %d letters on a line, the name moves %d times\n", struck, letters, moves);
    CHECK(letters > 1000);
    CHECK(struck == 0);
    CHECK(moves < 12);
}

// The way around the star comes from ahead of the eye, passes it, and comes back into the picture elsewhere.
TEST("camera/a way that passes the eye is a line for the names as far as it is seen, and none from there to where it comes back") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    ImpactParams params;
    params.particleCount = 4000;
    params.bodies = {{BodyType::Star, 1}, {BodyType::Planet, 1, 0.3f, {6, 0, 0}, {0, 0.2064f, 0}}};
    ScenarioBuilder builder;
    const Staging& staging = builder.stage(params);
    const Scene scene = mixedFromStaging(staging, 0);
    const SceneBody& planet = *scene.find(2);
    int struck = 0, letters = 0, passing = 0, back = 0, moved = 0, needless = 0;
    for (const double far : {8.0, 14.0, 40.0})
        for (const double pitch : {-1.0, -0.6, -0.3, -0.12, -0.05, 0.05, 0.12, 0.3, 0.6, 1.0})
            for (int i = 0; i < 72; ++i) {
                Camera camera = cameraFor(kLayouts[0], 1.0);
                camera.setLeast(2 * planet.radius);
                camera.jumpTo({toDouble(planet.pos), far * planet.radius, kPi / 36 * i, pitch});
                const CameraMatrices m = camera.matrices();
                std::vector<gpu::Glyph> alone;  // the names as they stand without any way
                for (const bool ways : {false, true}) {
                    DrawList d;
                    d.begin(lines.data(), glyphs.data(), m, 2.625f);
                    ScenePaint paint{scene};
                    if (ways) paint.staging = &staging;
                    paint.overlays = OVERLAY_LABELS;
                    paintScene(d, paint);
                    const std::span<const gpu::Glyph> now{glyphs.data(), d.glyphCount()};
                    if (!ways) {
                        alone.assign(now.begin(), now.end());
                        continue;
                    }
                    const std::span<const gpu::LineSegment> all{lines.data(), d.lineCount()};
                    struck += lettersOnLines(all, now, m);
                    letters += int(now.size());
                    const bool same = std::equal(now.begin(), now.end(), alone.begin(), alone.end(), [](const gpu::Glyph& a, const gpu::Glyph& b) {
                        return a.rect.x == b.rect.x && a.rect.y == b.rect.y;
                    });
                    moved += !same;
                    needless += !same && lettersOnLines(all, alone, m, 3.5f) == 0;
                    int leaves = 0, returns = 0;
                    for (const gpu::LineSegment& l : all) {
                        const bool a = dot(Vec3f{l.a.x, l.a.y, l.a.z} - m.eye, m.forward) > 0, b = dot(Vec3f{l.b.x, l.b.y, l.b.z} - m.eye, m.forward) > 0;
                        leaves += l.b.w > 0 && a && !b;
                        returns += l.b.w > 0 && !a && b;
                    }
                    passing += leaves + returns > 0;
                    back += leaves > 0 && returns > 0;
                }
            }
    std::printf("    it passes the eye in %d of 2160 pictures and comes back in %d; %d of %d letters on a line; names step aside in %d, in %d for nothing\n",
                passing, back, struck, letters, moved, needless);
    CHECK(back > 500);
    CHECK(struck == 0);
    CHECK(moved > 50 && needless == 0);
}

// Three of the ready-made scenes as they wait for the start. Right beside the hole or the planet there is a way or a ring everywhere.
TEST("camera/names that rest stand farther out rather than on a way or a ring") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    int struck = 0, letters = 0, clean = 0, pictures = 0;
    for (const std::vector<PlacedBody>& bodies : std::vector<std::vector<PlacedBody>>{
             {{Hole, 1e5f}, {Star, 1, 0.3f, {92.8f, 0, 0}, {-1.375f, 7.65f, 0}}},
             {{Hole, 4.3e6f}, {Star, 14, 0.3f, {607.3f, 0, 0}, {-54.3f, 28.9f, 0}}},
             {{Planet, 1, 0.3f, {-0.9f, -0.19f, -0.1f}}, {Planet, 0.7f, 0.3f, {3.6f, 0.81f, 0.3f}}, {Planet, 0.5f, 0.3f, {-4.4f, 3.61f, -0.1f}},
              {Planet, 0.6f, 0.3f, {-3.5f, -4.79f, 0.2f}}, {Planet, 0.3f, 0.3f, {2.1f, -5.69f, -0.5f}}, {Planet, 0.4f, 0.3f, {5.1f, 6.01f, -0.1f}}}}) {
        ImpactParams params;
        params.particleCount = 4000;
        params.bodies = bodies;
        ScenarioBuilder builder;
        const Staging& staging = builder.stage(params);
        const Scene scene = mixedFromStaging(staging, 0);
        float far = 0;
        for (const SceneBody& b : scene.bodies) far = std::max(far, length(b.pos) + b.radius);
        for (const Panels& p : {kLayouts[0], kLayouts[5]})
            for (int i = 0; i < 72; ++i) {
                Camera camera = cameraFor(p, 1.0);
                camera.setMost(1e5);
                camera.jumpTo({{}, camera.framingDistance(far, 1.0), kPi / 36 * i, 0.45});
                const CameraMatrices m = camera.matrices();
                std::array<uint8_t, 64> memory{};
                DrawList d;
                d.begin(lines.data(), glyphs.data(), m, 2.625f);
                ScenePaint paint{scene};
                paint.staging = &staging;
                paint.overlays = OVERLAY_LABELS;
                paint.labelMemory = &memory;
                paintScene(d, paint);
                const int on = lettersOnLines({lines.data(), d.lineCount()}, {glyphs.data(), d.glyphCount()}, m);
                letters += int(d.glyphCount());
                struck += on;
                clean += on == 0;
                ++pictures;
            }
    }
    std::printf("    %d of %d letters on a line, %d of %d pictures without any\n", struck, letters, clean, pictures);
    CHECK(letters > 25000);
    CHECK(clean > 415);
}

// "falls in, 56.3 million mph" beside the tip that a finger pulls at: once the view rests, and while it turns.
TEST("camera/the text of the arrow in the scene builder keeps off bodies, ways and rings, and does not hop around") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr Color kText = rgb(0xF4B63F);
    const std::vector<PlacedBody> rogue{{Hole, 10, 0.3f, {-0.636f, -0.273f, -0.036f}, {0.078f, 0, 0}}, {Star, 1, 0.3f, {6.364f, 2.727f, 0.364f}, {-0.78f, -0.015f, -0.038f}},
                                        {Planet, 1, 0.3f, {8.464f, 2.727f, 0.364f}, {-0.78f, 0.334f, -0.038f}}, {Planet, 3, 0.3f, {4.964f, 5.127f, 0.364f}, {-1.042f, -0.168f, -0.038f}},
                                        {Planet, 8, 0.3f, {6.964f, -0.873f, 0.364f}, {-0.079f, -0.628f, 0}}},
        worlds{{Planet, 1, 0.3f, {-0.9f, -0.19f, -0.1f}}, {Planet, 0.7f, 0.3f, {3.6f, 0.81f, 0.3f}}, {Planet, 0.5f, 0.3f, {-4.4f, 3.61f, -0.1f}}, {Planet, 0.6f, 0.3f, {-3.5f, -4.79f, 0.2f}}},
        torn{{Hole, 1e5f}, {Star, 1, 0.3f, {92.8f, 0, 0}, {-1.375f, 7.65f, 0}}, {Planet, 1, 0.3f, {-44.88f, 41.11f, 0}, {8.511f, -27.87f, 0}}};
    int letters = 0, struck = 0, covered = 0, clean = 0, pictures = 0, moves = 0, back = 0, turns = 0;
    for (const auto& [bodies, chosen] : {std::pair(torn, 2), std::pair(torn, 1), std::pair(rogue, 1), std::pair(rogue, 3), std::pair(worlds, 1), std::pair(worlds, 3)}) {
        ImpactParams params;
        params.particleCount = 4000;
        params.bodies = bodies;
        ScenarioBuilder builder;
        const Staging& staging = builder.stage(params);
        const Scene scene = mixedFromStaging(staging, 0);
        Bench bench;
        bench.open = true;
        bench.chosen = chosen;
        float far = 0;
        for (const SceneBody& b : scene.bodies) far = std::max(far, length(b.pos) + b.radius);
        for (const Panels& p : {kLayouts[0], kLayouts[10]}) {
            std::array<uint8_t, 64> kept{};
            uint8_t last = 0, before = 0;
            ++turns;
            for (int i = 0; i < 360; ++i) {
                Camera camera = cameraFor(p, 1.0);
                camera.setMost(1e5);
                camera.jumpTo({{}, camera.framingDistance(far, 1.0), kPi / 180 * i, 0.45});
                const CameraMatrices m = camera.matrices();
                std::array<uint8_t, 64> anew{};
                DrawList d;
                for (const bool turning : {true, false}) {
                    d.begin(lines.data(), glyphs.data(), m, 2.625f);
                    ScenePaint paint{scene};
                    paint.staging = &staging;
                    paint.overlays = OVERLAY_LABELS;
                    paint.building = true;
                    paint.chosen = chosen;
                    paint.arrow = bench.arrow(m, 2.625f, params);
                    paint.labelMemory = turning ? &kept : &anew;
                    paintScene(d, paint);
                }
                moves += i > 0 && kept[62] != last;
                back += i > 1 && kept[62] != last && kept[62] == before;
                before = std::exchange(last, kept[62]);
                std::vector<gpu::Glyph> text;
                for (uint32_t g = 0; g < d.glyphCount(); ++g)
                    if (glyphs[g].color.x == kText.r && glyphs[g].color.y == kText.g && glyphs[g].color.z == kText.b) text.push_back(glyphs[g]);
                const int on = lettersOnLines({lines.data(), d.lineCount()}, text, m), were = covered;
                for (const gpu::Glyph& c : text)
                    for (const SceneBody& b : scene.bodies) {
                        float x, y, depth;
                        covered += m.project(b.pos, x, y, depth) && std::hypot(c.rect.x + 0.5f * c.rect.z - x, c.rect.y + 0.5f * c.rect.w - y) < b.radius / m.pixelSize(depth);
                    }
                letters += int(text.size());
                struck += on;
                clean += on == 0 && covered == were;
                ++pictures;
            }
        }
    }
    std::printf("    %d of %d letters on a line and %d on a body, %d of %d pictures without any; it moves %.1f times in a turn, %d times right back\n", struck, letters,
                covered, clean, pictures, double(moves) / turns, back);
    CHECK(letters > 30000);
    CHECK(covered == 0);
    CHECK(clean > pictures * 98 / 100);
    CHECK(moves < 14 * turns);
    CHECK(back < 10);
}

// Two holes with discs around each other, and a star that comes by: the bright discs are no place for a name.
TEST("camera/the names of black holes keep off their glowing discs") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr float kPx = 2.625f, kHorizon = 18.25f;
    Scene scene;
    scene.mixed = true;
    scene.unit = {units::kStarLength};
    const auto body = [&](uint32_t id, ClumpKind kind, float radius, double suns) {
        SceneBody b;
        b.id = id;
        b.kind = kind;
        b.ordinal = kind == ClumpKind::Hole ? id : 1;
        b.radius = radius;
        b.massLunar = suns * units::kSunMass / units::kLunarMass;
        scene.bodies.push_back(b);
    };
    body(1, ClumpKind::Hole, kShadow * kHorizon, 4.3e6);
    body(2, ClumpKind::Hole, kShadow * kHorizon, 4.3e6);
    body(3, ClumpKind::Star, 4, 10);
    for (uint32_t id : {1u, 2u}) {
        SceneHole h{id};
        h.horizon = kHorizon;
        h.disc = {1.0f, 9.0f, normalize(Vec3f{0.3f, id == 1 ? -0.2f : 0.1f, 1})};
        scene.holes.push_back(h);
    }
    std::array<uint8_t, 64> memory{};
    int covered = 0, written = 0, pictures = 0, crossed = 0;
    for (const Panels& p : {kLayouts[0], kLayouts[1], kLayouts[10]})
        for (int step = 0; step < 240; ++step) {
            const float a = 0.05f * float(step), b = 1.0f - 0.031f * float(step);
            for (int k = 0; k < 2; ++k) scene.bodies[size_t(k)].pos = scene.holes[size_t(k)].pos = Vec3f{std::cos(a), std::sin(a), 0} * (k ? 190.0f : -190.0f);
            scene.bodies[2].pos = Vec3f{std::cos(b), std::sin(b), 0.1f} * 560.0f;
            Camera camera = cameraFor(p, 1.0);
            camera.setMost(1e5);
            camera.jumpTo({{}, camera.framingDistance(560, 1.0), -1.1, 0.45});
            const CameraMatrices m = camera.matrices();
            DrawList d;
            d.begin(lines.data(), glyphs.data(), m, kPx);
            ScenePaint paint{scene};
            paint.overlays = OVERLAY_LABELS;
            paint.labelMemory = &memory;
            paintScene(d, paint);
            ++pictures;
            written += int(d.glyphCount());
            for (const SceneHole& h : scene.holes) {
                // Whether a dot of the picture shows the disc, if light went straight.
                const auto on = [&](float x, float y, float share) {
                    const Vec3f n = h.disc.axis, u = normalize(cross(n, Vec3f{0.1f, 1, 0.2f})), v = cross(n, u);
                    bool inside = false;
                    float px = 0, py = 0;
                    for (int i = 0; i <= 48; ++i) {
                        const float t = float(i) / 24.0f * float(kPi), r = share * h.disc.end * h.horizon;
                        float qx, qy, depth;
                        if (!m.project(h.pos + (u * std::cos(t) + v * std::sin(t)) * r, qx, qy, depth)) return false;
                        if (i > 0 && (py > y) != (qy > y) && x < px + (y - py) / (qy - py) * (qx - px)) inside = !inside;
                        px = qx;
                        py = qy;
                    }
                    return inside;
                };
                for (uint32_t i = 0; i < d.glyphCount(); ++i) covered += on(glyphs[i].rect.x + glyphs[i].rect.z / 2, glyphs[i].rect.y + glyphs[i].rect.w / 2, 0.75f);
                for (uint32_t i = 0; i < d.lineCount(); ++i)
                    if (lines[i].extra.x > 0) crossed += on((lines[i].a.x + lines[i].b.x) / 2, (lines[i].a.y + lines[i].b.y) / 2, 0.75f);
            }
        }
    std::printf("    %d of %d letters and %d lines on a disc, in %d pictures\n", covered, written, crossed, pictures);
    CHECK(written > 55 * pictures);
    CHECK_NEAR(covered, 0, 0.002 * written);
    CHECK_NEAR(crossed, 0, 0.02 * pictures);
}

// Its light goes around the hole on either side, and what is drawn in the picture has to go with it.
TEST("camera/a line behind a black hole is bent without a gap, and as before where there is none") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    Camera camera = cameraFor(kLayouts[0], 6.0);
    camera.setHoles({Vec4f{0, 0, 0, 0.4f}});
    const CameraMatrices bent = camera.matrices();
    camera.setHoles({});
    const CameraMatrices straight = camera.matrices();
    const Vec3f away = bent.forward * 4.0f, middle = away + bent.up * 1.2f, from = middle - bent.right * 5.0f, to = middle + bent.right * 5.0f;
    const Color dim{1, 1, 1, 0.2f}, bright{1, 1, 1, 0.8f};
    DrawList d;
    d.begin(lines.data(), glyphs.data(), straight, 2.625f);
    d.line(from, to, dim, bright, {2, 0, 0});
    CHECK(d.lineCount() == 1);
    CHECK(lines[0].a.x == from.x && lines[0].b.y == to.y && lines[0].colorA.w == 0.2f && lines[0].colorB.w == 0.8f);

    d.begin(lines.data(), glyphs.data(), bent, 2.625f);
    d.line(from, to, dim, bright, {2, 0, 0});
    const uint32_t n = d.lineCount();
    CHECK(n > 4 && n <= 64);
    int apart = 0, darker = 0;
    double off = 0, corner = 0;
    Vec3f last{};
    for (uint32_t i = 0; i < n; ++i) {
        const gpu::LineSegment& l = lines[i];
        darker += l.colorB.w <= l.colorA.w;
        CHECK_NEAR(l.extra.w, (i > 0 ? 1 : 0) + (i + 1 < n ? 2 : 0), 0);
        if (i > 0) apart += lines[i - 1].b.x != l.a.x || lines[i - 1].b.y != l.a.y || lines[i - 1].b.z != l.a.z;
        // The middle of each piece lies where that place is really seen. How far along it is, its color tells.
        float x, y, qx, qy, rx, ry, depth;
        const float t = ((l.colorA.w + l.colorB.w) / 2 - dim.a) / (bright.a - dim.a);
        CHECK(bent.project(lerp(from, to, t), x, y, depth));
        CHECK(straight.project({l.a.x, l.a.y, l.a.z}, qx, qy, depth) && straight.project({l.b.x, l.b.y, l.b.z}, rx, ry, depth));
        const float lx = std::exchange(last.x, qx), ly = std::exchange(last.y, qy);
        off = std::max(off, double(std::abs((x - qx) * (ry - qy) - (y - qy) * (rx - qx)) / std::hypot(rx - qx, ry - qy)));
        if (i == 0) continue;
        const Vec3f u = normalize(Vec3f{qx - lx, qy - ly, 0}), v = normalize(Vec3f{rx - qx, ry - qy, 0});
        corner = std::max(corner, std::acos(std::clamp(double(dot(u, v)), -1.0, 1.0)) * 180 / kPi);
    }
    std::printf("    %u pieces, at most %.2f dots beside the way that is seen, corners of %.1f degrees\n", n, off, corner);
    CHECK_NEAR(apart, 0, 0);
    CHECK_NEAR(darker, 0, 0);
    CHECK_NEAR(off, 0, 1.0);

    // One that passes exactly behind it, up to a hair, is seen all around it on that side, and nowhere across.
    const Vec3f hair = away + bent.up * 1e-4f;
    d.begin(lines.data(), glyphs.data(), bent, 2.625f);
    d.line(hair - bent.right * 5.0f, hair + bent.right * 5.0f, bright, bright, {2, 0, 0});
    double farthest = 0;
    for (int k = 0; k <= 4000; ++k) {  // closer and closer to its middle
        const float t = std::copysign(std::pow(10.0f, float(-std::abs(k - 2000)) / 400), float(k) - 2000.5f) * 5;
        float x, y, ax, ay, bx, by, depth, beside = 1e9f;
        if (!bent.project(hair + bent.right * t, x, y, depth)) continue;
        for (uint32_t i = 0; i < d.lineCount(); ++i) {
            if (!straight.project({lines[i].a.x, lines[i].a.y, lines[i].a.z}, ax, ay, depth) || !straight.project({lines[i].b.x, lines[i].b.y, lines[i].b.z}, bx, by, depth)) continue;
            const float ux = bx - ax, uy = by - ay, f = std::clamp(((x - ax) * ux + (y - ay) * uy) / std::max(ux * ux + uy * uy, 1e-9f), 0.0f, 1.0f);
            beside = std::min(beside, std::hypot(ax + ux * f - x, ay + uy * f - y));
        }
        farthest = std::max(farthest, double(beside));
    }
    std::printf("    exactly behind it: %u pieces, at most %.2f dots beside the way that is seen\n", d.lineCount(), farthest);
    CHECK_NEAR(farthest, 0, 1.5);
    CHECK(d.lineCount() < 400);

    // A way in front of a hole is seen all along.
    d.begin(lines.data(), glyphs.data(), bent, 2.625f);
    d.line(bent.forward * -1.0f - bent.right * 5.0f, bent.forward * -1.0f + bent.right * 5.0f, bright, bright, {2, 0, 0});
    CHECK(d.lineCount() >= 1 && lines[0].colorA.w == 0.8f);
    // One that leads into it from the front and out again behind it ends where the hole hides it, and comes back beside its shadow.
    const Vec3f in = bent.forward * -3.0f - bent.right * 2.0f + bent.up * 0.1f, out = bent.forward * 3.0f + bent.right * 2.0f - bent.up * 0.1f;
    d.begin(lines.data(), glyphs.data(), bent, 2.625f);
    d.line(in, out, dim, bright, {2, 0, 0});
    double ends = 0, back = 1;
    int stray = 0;
    for (uint32_t i = 0; i < d.lineCount(); ++i) {
        const gpu::LineSegment& l = lines[i];
        const double t0 = (l.colorA.w - dim.a) / (bright.a - dim.a), t1 = (l.colorB.w - dim.a) / (bright.a - dim.a);
        for (const auto& [t, seen] : {std::pair{t0, l.a}, std::pair{t1, l.b}}) {
            if (t < -1e-4) continue;  // hidden
            const Vec3f at{seen.x, seen.y, seen.z};
            const float behind = dot(at, bent.forward), aside = length(at - bent.forward * behind);
            stray += length(lerp(in, out, float(t))) < 0.396f || (behind > 0 && aside < 2.5f * 0.4f);
            if (t < 0.5) ends = std::max(ends, t);
            else back = std::min(back, t);
        }
    }
    std::printf("    in front of it seen up to %.3f of the way, behind it from %.3f\n", ends, back);
    CHECK(stray == 0);
    CHECK(ends > 0.4 && ends < 0.5 && back > 0.5 && back < 1);
}

// How much of the light of lines lies on the disc of a hole, seen without any bending.
template <class Disc>
double lightOn(const CameraMatrices& m, const std::vector<gpu::LineSegment>& lines, uint32_t n, const Disc& on) {
    double light = 0;
    for (uint32_t i = 0; i < n; ++i)
        for (float t : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
            const gpu::LineSegment& l = lines[i];
            float x, y, depth;
            if (m.project(lerp(Vec3f{l.a.x, l.a.y, l.a.z}, Vec3f{l.b.x, l.b.y, l.b.z}, t), x, y, depth) && on(x, y)) light = std::max(light, double(std::lerp(l.colorA.w, l.colorB.w, t)));
        }
    return light;
}

// A grid of 50 units to each side would be a little plate before the shadow of a giant hole, and the ring a row of dots.
TEST("camera/grid and ring of a wide scene go around its bodies, are bent as they are, and leave the black hole alone") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr float kPx = 2.5f;
    const auto star = [](float x, float y) { return PlacedBody{BodyType::Star, 5, 0.3f, {x, y, 0}, {}}; };
    ScenarioBuilder builder;
    ImpactParams params;
    params.particleCount = 4000;
    struct Picture { CameraMatrices m; uint32_t grid, all; };  // lines of the grid alone, and with those of the ring behind them
    const auto draw = [&](const Scene& s, double pitch) {
        std::array<Vec4f, MAX_HOLES> holes{};
        for (size_t k = 0; k < s.holes.size(); ++k) holes[k] = {s.holes[k].pos.x, s.holes[k].pos.y, s.holes[k].pos.z, s.holes[k].horizon};
        Camera camera = cameraFor(kLayouts[0], 1.0);
        camera.setMost(1e5);
        camera.setHoles(holes);
        camera.jumpTo({{}, 3000, -1.1, pitch});
        Picture p{camera.matrices(), 0, 0};
        ScenePaint paint{s};
        for (const float ring : {0.0f, 1.0f}) {
            DrawList d;
            d.begin(lines.data(), glyphs.data(), p.m, kPx);
            paint.grid = 1;
            paint.ring = ring;
            paint.overlays = OVERLAY_GRID;
            paintScene(d, paint);
            (ring > 0 ? p.all : p.grid) = d.lineCount();
            CHECK(d.lineCount() < Renderer::kMaxLines / 2);
        }
        return p;
    };
    // A small one keeps the grid and the ring of the planets, see grid.frag and torus.frag.
    params.bodies = {{BodyType::Hole, 10}, star(14, 0)};
    CHECK(draw(mixedFromStaging(builder.stage(params), 0), 0.45).all == 0);

    params.bodies = {{BodyType::Hole, 4.3e6f}, star(280, 0), star(0, -607)};
    const Scene s = mixedFromStaging(builder.stage(params), 0);
    const float horizon = s.holes.at(0).horizon;
    const auto spots = [&](const Picture& p, uint32_t from, uint32_t to, const auto& each) {  // from the hole, in Sun radii, with their light
        float x0, y0, depth, x, y, away;
        CHECK(p.m.project(s.holes[0].pos, x0, y0, depth));
        for (uint32_t i = from; i < to; ++i)
            for (const auto& [end, c] : {std::pair{lines[i].a, lines[i].colorA}, std::pair{lines[i].b, lines[i].colorB}})
                if (p.m.onDisplay({end.x, end.y, end.z}, x, y, away)) each((x - x0) * p.m.pixelSize(depth), (y0 - y) * p.m.pixelSize(depth), c.w);
    };
    const Picture above = draw(s, 1.5);
    float right = 0, left = 0, up = 0, down = 0, onHole = 0;
    spots(above, 0, above.grid, [&](float x, float y, float light) {
        if (light > 0.03f) right = std::max(right, x), left = std::max(left, -x), up = std::max(up, y), down = std::max(down, -y);
        if (std::hypot(x, y) < 0.95f * 2.598f * horizon) onHole = std::max(onHole, light);
    });
    std::printf("    %u lines, %.0f Sun radii to the right, %.0f to the left, %.0f up, %.0f down, light of %.3f on the hole\n", above.grid, right, left, up, down, onHole);
    CHECK(std::min({right, left, up, down}) > 607);
    CHECK_NEAR(onHole, 0, 0.01);
    // The ring is closed, and no thinner anywhere than a line that is easily seen.
    std::array<bool, 72> seen{};
    float thinnest = 1e9f;
    spots(above, above.grid, above.all, [&](float x, float y, float light) {
        if (light > 0.3f && std::abs(std::hypot(x, y) / s.roche - 1) < 0.1f) seen[size_t((std::atan2(y, x) / (2 * float(kPi)) + 0.5f) * 71.99f)] = true;
    });
    for (uint32_t i = above.grid; i < above.all; ++i) thinnest = std::min(thinnest, 2 * lines[i].a.w / kPx);
    std::printf("    the ring: %u lines, %.1f dp at least\n", above.all - above.grid, thinnest);
    CHECK(std::count(seen.begin(), seen.end(), true) == 72 && thinnest > 1);
    // From close above the plane what of it lies behind the hole is seen over it, as a star there is.
    const Picture low = draw(s, 0.1);
    float highest = 0;
    spots(low, low.grid, low.all, [&](float x, float y, float light) { if (light > 0.3f && std::abs(x) < horizon) highest = std::max(highest, y); });
    std::printf("    from low above, the far side of the ring is seen %.0f Sun radii over the hole's middle, unbent it would be %.0f\n", highest, s.roche * std::sin(0.1));
    CHECK(highest > 1.2f * 2.598f * horizon);
}

// A planet beside stars on its way into a hole, seen from close by, and a star. A trail up to the middle of one looks like a stick
// in a ball, and what a hole leaves of a planet is no more than a cloud, through which one would see it.
TEST("camera/the trail of a planet or a star fades away before it, and before what a black hole leaves of it, and never by leaps") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr double kInterval = 0.5, kStart = 60;
    for (const bool star : {false, true}) {
        const auto at = [&](double time) {
            Clump c;
            c.id = 3;
            c.kind = star ? ClumpKind::Star : ClumpKind::Planet;
            c.radius = star ? 1 : 0.018;
            c.mass = (star ? units::kSunEarths : 8.0) * units::kSunMass / units::kSunEarths;
            c.pos = {kStart - time, 0.05 * time, 0};
            c.vel = {-1, 0.05, 0};
            return c;
        };
        Recorder history;
        history.reset(1, {4096, {}, 0}, kInterval);
        const std::vector<uint32_t> words(SNAPSHOT_WORDS);
        for (int i = 0; i <= 90; ++i) {
            history.append(kInterval * i, {}, words.data());
            Snapshot& s = *history.find(history.back().serial);
            s.clumps = {at(kInterval * i)};
            s.analyzed = true;
        }
        Camera camera = cameraFor(kLayouts[0], 1.0);
        camera.setLeast(0.01);
        double whole = 0, apart = 0, beside = 1, before = -1, leap = 0;
        for (double time = 15; time < 44; time += 0.1) {
            Scene scene = sceneFromRecording(history, time);
            scene.mixed = true;
            scene.unit = {units::kStarLength};
            SceneHole h{1};
            h.mass = 1e5 * units::kSunMass;
            h.horizon = 0.42f;
            scene.holes = {h};
            SceneBody& b = scene.bodies[0];
            const float torn = star ? 0 : tidesOn(scene, b).done;
            if (torn >= 2) b.kind = ClumpKind::Clump;
            camera.jumpTo({toDouble(b.pos), 14.0 * b.radius, -1.2, 0.4});
            const CameraMatrices m = camera.matrices();
            DrawList d;
            d.begin(lines.data(), glyphs.data(), m, 2.625f);
            ScenePaint paint{scene};
            paint.overlays = OVERLAY_TRAILS;
            paint.history = &history;
            paintScene(d, paint);
            float x0, y0, depth;
            CHECK(m.project(b.pos, x0, y0, depth));
            const float wide = (star ? b.radius : drawnRadius(m, scene, b, 2.625f)) / m.pixelSize(depth);
            const auto light = [&](float from, float to) {
                return lightOn(m, lines, d.lineCount(), [&](float x, float y) { const float r = std::hypot(x - x0, y - y0) / wide; return r >= from && r < to; });
            };
            const double inside = light(0, 1);
            (torn >= 1.5f ? apart : whole) = std::max(torn >= 1.5f ? apart : whole, inside);
            if (torn < 1) beside = std::min(beside, light(2, 6));
            if (before >= 0) leap = std::max(leap, std::abs(inside - before));
            before = inside;
        }
        std::printf("    %s: light of %.3f up to it, %.2f beside it, %.3f into what is left of it, changes by %.3f at most from one picture to the next\n",
                    star ? "star" : "planet", whole, beside, apart, leap);
        CHECK(whole < 0.05);
        CHECK(apart < 0.02);
        CHECK(beside > 0.2);
        CHECK(leap < 0.05);
    }
}

// As wide as from afar it would be a bar beside a body that fills a good part of the picture.
TEST("camera/a trail is easily seen from afar, and a fine line beside a planet or a star that is seen large") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    for (const bool star : {false, true}) {
        const float radius = star ? 1.0f : 0.018f;
        Recorder history;
        history.reset(1, {4096, {}, 0}, 0.5);
        const std::vector<uint32_t> words(SNAPSHOT_WORDS);
        for (int i = 0; i <= 90; ++i) {
            history.append(0.5 * i, {}, words.data());
            Snapshot& s = *history.find(history.back().serial);
            Clump c;
            c.id = 3;
            c.kind = star ? ClumpKind::Star : ClumpKind::Planet;
            c.radius = double(radius);
            c.mass = (star ? units::kSunEarths : 8.0) * units::kSunMass / units::kSunEarths;
            c.pos = {-0.5 * i, 0.025 * i, 0};
            c.vel = {-1, 0.05, 0};
            s.clumps = {c};
            s.analyzed = true;
        }
        Camera camera = cameraFor(kLayouts[0], 1.0);
        camera.setLeast(0.01);
        camera.setMost(1e5);
        float before = 0;
        for (float away = 6; away < 2000; away *= 1.2f) {  // in radii of the body
            Scene scene = sceneFromRecording(history, 40.2);
            scene.mixed = true;
            scene.unit = {units::kStarLength};
            const SceneBody& b = scene.bodies[0];
            camera.jumpTo({toDouble(b.pos), double(away * radius), -1.2, 0.4});
            const CameraMatrices m = camera.matrices();
            DrawList d;
            d.begin(lines.data(), glyphs.data(), m, 2.625f);
            ScenePaint paint{scene};
            paint.overlays = OVERLAY_TRAILS;
            paint.history = &history;
            paintScene(d, paint);
            float x, y, depth, widest = 0, brightest = 0;
            CHECK(m.project(b.pos, x, y, depth));
            const float size = radius / m.pixelSize(depth) / 2.625f;  // of the body in the picture, in dp
            for (uint32_t i = 0; i < d.lineCount(); ++i) widest = std::max(widest, 2 * lines[i].a.w / 2.625f), brightest = std::max(brightest, lines[i].colorB.w);
            if (size > 8 && size < 100 && std::abs(std::log2(size) - std::round(std::log2(size))) < 0.14f)
                std::printf("    %s of %.0f dp: a trail of %.1f dp, light %.2f\n", star ? "star" : "planet", size, widest, brightest);
            if (size < 8) CHECK(widest > 3 && brightest > 0.45f);
            if (size > 40) CHECK(widest > 1 && widest < 1.4f && brightest > 0.3f);
            if (before > 0) CHECK(widest >= before - 0.01f && widest < before + 0.8f);  // never by leaps
            before = widest;
        }
        CHECK(before > 3);
    }
}

TEST("camera/the trail of a black hole fades away before its glowing disc, and never by leaps") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr float kHorizon = 1.0f;
    constexpr double kInterval = 3.0;
    const auto at = [&](double time) {
        Clump c;
        c.id = 1;
        c.kind = ClumpKind::Hole;
        c.radius = kShadow * kHorizon;
        c.pos = {60 * std::cos(0.004 * time), 60 * std::sin(0.004 * time), 0.05 * time};
        c.vel = {-0.24 * std::sin(0.004 * time), 0.24 * std::cos(0.004 * time), 0.05};
        return c;
    };
    Recorder history;
    history.reset(1, {4096, {}, 0}, kInterval);
    const std::vector<uint32_t> words(SNAPSHOT_WORDS);
    for (int i = 0; i <= 80; ++i) {
        history.append(kInterval * i, {}, words.data());
        Snapshot& s = *history.find(history.back().serial);
        s.clumps = {at(kInterval * i)};
        s.analyzed = true;
    }
    Camera camera = cameraFor(kLayouts[0], 1.0);
    camera.setMost(1e5);
    for (double pitch : {0.1, 0.5, 1.2}) {
        camera.jumpTo({{45, 35, 5}, camera.framingDistance(50, 1.0), -1.1, pitch});
        const CameraMatrices m = camera.matrices();
        double onDisc = 0, brightest = 0, before = -1, leap = 0;
        for (double time = 217; time < 239; time += 0.25) {
            Scene scene = sceneFromRecording(history, time);
            scene.mixed = true;
            scene.unit = {units::kStarLength};
            SceneHole h{1};
            h.pos = scene.bodies[0].pos;
            h.horizon = kHorizon;
            h.disc = {1.0f, 12.0f, normalize(Vec3f{0.3f, -0.2f, 1})};
            scene.holes = {h};
            DrawList d;
            d.begin(lines.data(), glyphs.data(), m, 2.625f);
            ScenePaint paint{scene};
            paint.overlays = OVERLAY_TRAILS;
            paint.history = &history;
            paintScene(d, paint);
            onDisc = std::max(onDisc, lightOn(m, lines, d.lineCount(), [&](float x, float y) {
                // The rim of what glows brightly, as an oval in the picture.
                const Vec3f u = normalize(cross(h.disc.axis, Vec3f{0.1f, 1, 0.2f})), v = cross(h.disc.axis, u);
                bool inside = false;
                float px = 0, py = 0, qx, qy, depth;
                for (int i = 0; i <= 48; ++i, px = qx, py = qy) {
                    const float t = float(i) / 24.0f * float(kPi);
                    if (!m.project(h.pos + (u * std::cos(t) + v * std::sin(t)) * (0.78f * h.disc.end * h.horizon), qx, qy, depth)) return false;
                    if (i > 0 && (py > y) != (qy > y) && x < px + (y - py) / (qy - py) * (qx - px)) inside = !inside;
                }
                return inside;
            }));
            double light = 0;
            for (uint32_t i = 0; i < d.lineCount(); ++i) {
                float ax, ay, bx, by, depth;
                const gpu::LineSegment& l = lines[i];
                if (!m.project({l.a.x, l.a.y, l.a.z}, ax, ay, depth) || !m.project({l.b.x, l.b.y, l.b.z}, bx, by, depth)) continue;
                light += double(std::hypot(bx - ax, by - ay) * (l.colorA.w + l.colorB.w) / 2);
                brightest = std::max(brightest, double(l.colorB.w));
                if (!(int(l.extra.w) & 2)) CHECK(l.colorB.w < 0.02f);  // where it ends
            }
            if (before > 0) leap = std::max(leap, std::abs(light / before - 1));
            before = light;
        }
        std::printf("    at most %.3f of the light on the disc, %.2f beside it, changes by %.3f at most from one picture to the next\n", onDisc, brightest, leap);
        CHECK(brightest > 0.1);
        CHECK_NEAR(onDisc, 0, 0.02);
        CHECK_NEAR(leap, 0, 0.005);
    }
}

TEST("camera/the name of a star in front of a glowing disc keeps its line off the other lines") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    constexpr float kHorizon = 18.25f;
    Scene scene;
    scene.mixed = true;
    scene.unit = {units::kStarLength};
    const auto body = [&](uint32_t id, ClumpKind kind, float radius, double suns) {
        SceneBody b;
        b.id = b.ordinal = id;
        b.kind = kind;
        b.radius = radius;
        b.massLunar = suns * units::kSunMass / units::kLunarMass;
        scene.bodies.push_back(b);
    };
    body(1, ClumpKind::Hole, kShadow * kHorizon, 4.3e6);
    body(2, ClumpKind::Hole, kShadow * kHorizon, 4.3e6);
    body(3, ClumpKind::Star, 4, 1);
    for (uint32_t id : {1u, 2u}) {
        SceneHole h{id};
        h.horizon = kHorizon;
        h.disc = {1.0f, 9.0f, normalize(Vec3f{0.3f, -0.2f, 1})};
        scene.holes.push_back(h);
    }
    Camera camera = cameraFor(kLayouts[0], 1.0);
    camera.setMost(1e5);
    camera.jumpTo({{}, camera.framingDistance(400, 1.0), -1.1, 0.45});
    const CameraMatrices m = camera.matrices();
    std::array<uint8_t, 64> memory{};
    int crossing = 0, pictures = 0;
    for (float far : {90.0f, 110.0f, 130.0f})
        for (int step = 0; step < 720; ++step) {
            // The holes go around each other, the star goes around one of them, in front of its disc.
            const float a = 0.01f * float(step), b = 0.7f - 0.037f * float(step);
            for (int k = 0; k < 2; ++k) scene.bodies[size_t(k)].pos = scene.holes[size_t(k)].pos = Vec3f{std::cos(a), std::sin(a), 0} * (k ? 190.0f : -190.0f);
            scene.bodies[2].pos = scene.bodies[1].pos + (m.right * std::cos(b) + m.up * (0.6f * std::sin(b))) * far - m.forward * 100.0f;
            DrawList d;
            d.begin(lines.data(), glyphs.data(), m, 2.625f);
            ScenePaint paint{scene};
            paint.overlays = OVERLAY_LABELS;
            paint.labelMemory = &memory;
            paintScene(d, paint);
            ++pictures;
            const auto side = [](const gpu::LineSegment& l, float x, float y) { return (l.b.x - l.a.x) * (y - l.a.y) - (l.b.y - l.a.y) * (x - l.a.x); };
            for (uint32_t i = 0; i < d.lineCount(); ++i)
                for (uint32_t k = 0; k < i; ++k) {
                    const gpu::LineSegment &l = lines[i], &o = lines[k];
                    crossing += side(l, o.a.x, o.a.y) * side(l, o.b.x, o.b.y) < -1 && side(o, l.a.x, l.a.y) * side(o, l.b.x, l.b.y) < -1;
                }
        }
    std::printf("    lines cross in %d of %d pictures\n", crossing, pictures);
    CHECK(crossing == 0);
}

// A star that a black hole tears swells to several times its size, and the camera stays as close as it was.
TEST("camera/the name of a followed star that has swollen beyond the picture still leads to the star") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs);
    Scene scene;
    scene.mixed = true;
    scene.unit = {units::kStarLength};
    SceneBody star;
    star.id = 2;
    star.kind = ClumpKind::Star;
    star.massLunar = 0.54 * units::kSunMass / units::kLunarMass;
    scene.bodies = {star, star};
    scene.bodies[0].id = 1;
    scene.bodies[0].pos = {0, 900, 0};  // far behind the eye
    int pictures = 0, away = 0, brackets = 0;
    for (const Panels& p : {kLayouts[0], kLayouts[1], kLayouts[10]}) {
        Camera camera = cameraFor(p, 1.0);
        camera.jumpTo({{}, camera.framingDistance(3.2, 1.0), 1.1, 0.45});
        const CameraMatrices m = camera.matrices();
        std::array<uint8_t, 64> memory{};
        for (float radius = 1; radius < 9; radius *= 1.05f) {
            scene.bodies[1].radius = radius;
            DrawList d;
            d.begin(lines.data(), glyphs.data(), m, 2.625f);
            ScenePaint paint{scene};
            paint.overlays = OVERLAY_LABELS;
            paint.labelMemory = &memory;
            paint.trackId = 2;
            paintScene(d, paint);
            ++pictures;
            CHECK(d.glyphCount() > 5);
            bool leads = false;  // from where the star is seen to its name: the line begins at the star, in the free part of the picture
            for (uint32_t i = 0; i < d.lineCount(); ++i) {
                const auto& from = lines[i].a;
                leads |= lines[i].extra.x > 0 && from.x > m.freeL && from.x < m.freeR && from.y > m.freeT && from.y < m.freeB;
            }
            away += !leads;
            brackets += d.lineCount() >= 10;
        }
    }
    std::printf("    in %d of %d pictures its name leads elsewhere\n", away, pictures);
    CHECK(away == 0 && brackets > 30);
}

// While two suns merge, their names have to make room for each other several times a second.
TEST("camera/in a scene a name glides to another place, and is there a quarter of a second later") {
    std::vector<gpu::LineSegment> lines(Renderer::kMaxLines);
    std::vector<gpu::Glyph> glyphs(Renderer::kMaxGlyphs), still(Renderer::kMaxGlyphs);
    constexpr float kPx = 2.625f, kPicture = 1 / 60.0f;
    Scene scene;
    scene.mixed = true;
    scene.unit = {units::kStarLength};
    for (uint32_t id : {1u, 2u}) {
        SceneBody b;
        b.id = b.ordinal = id;
        b.kind = ClumpKind::Star;
        b.radius = 1;
        b.massLunar = units::kSunMass / units::kLunarMass;
        scene.bodies.push_back(b);
    }
    Camera camera = cameraFor(kLayouts[0], 1.0);
    camera.setMost(1e5);
    camera.jumpTo({{}, camera.framingDistance(4, 1.0), -1.1, 0.45});
    const CameraMatrices m = camera.matrices();
    std::array<uint8_t, 64> memory{};
    std::array<TagGlide, 64> glide{};
    int hops = 0, gliding = 0;
    double leap = 0, jump = 0, off = 0;
    for (int i = 0; i < 1200; ++i) {
        // They go around each other, nearer and nearer, and stand still now and then.
        const float t = float(i - std::max(i % 200 - 140, 0)) * kPicture, a = 2.4f * t, far = 2.2f - 0.1f * t;
        for (int k = 0; k < 2; ++k) scene.bodies[size_t(k)].pos = Vec3f{std::cos(a), std::sin(a), 0} * (k ? far : -far);
        const auto was = memory;
        const auto then = glide;
        const auto paint = [&](std::vector<gpu::Glyph>& to, std::array<TagGlide, 64>* with) {
            auto kept = was;
            DrawList d;
            d.begin(lines.data(), to.data(), m, kPx);
            ScenePaint paint{scene};
            paint.overlays = OVERLAY_LABELS;
            paint.labelMemory = with ? &memory : &kept;
            paint.labelGlide = with;
            paint.seconds = kPicture;
            paintScene(d, paint);
            return d.glyphCount();
        };
        const uint32_t n = paint(glyphs, &glide);
        CHECK(n == paint(still, nullptr) && n > 0);
        for (size_t id : {1u, 2u}) {
            const TagGlide &x = then[id], &y = glide[id];
            if (!y.drawn || !y.before) continue;
            const auto way = [&](size_t part) { return double(std::hypot(y.at[part] - x.at[part], y.at[part + 1] - x.at[part + 1])); };
            leap = std::max({leap, way(0), way(2), way(5)});
            hops += (was[id] & 15) != (memory[id] & 15);
            gliding += y.left > 0;
            if ((was[id] & 15) != (memory[id] & 15)) jump = std::max(jump, double(std::hypot(x.at[5] - (y.at[5] - y.off[5]), x.at[6] - (y.at[6] - y.off[6]))));
        }
        if (i % 200 < 190) continue;  // by now everything stands still
        for (uint32_t k = 0; k < n; ++k) off = std::max({off, double(std::abs(glyphs[k].rect.x - still[k].rect.x)), double(std::abs(glyphs[k].rect.y - still[k].rect.y))});
    }
    std::printf("    %d hops of up to %.0f pixels, at most %.0f in a picture\n", hops, jump, leap);
    CHECK(hops > 5 && jump > 100);
    CHECK(gliding < 16 * hops + 1);
    CHECK_NEAR(leap, 0, 0.16 * jump);
    CHECK_NEAR(off, 0, 0);
}

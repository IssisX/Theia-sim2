// Framing and labels: the picture has to stay clear of the interface panels, and tags of the planets.
#include "check.h"
#include "engine/scene.h"

using namespace theia;

namespace {

struct Panels { float width, height, left, top, right, bottom, cornerX, cornerY; };

// The screens of a Galaxy Z Fold 6, some with panels folded away, and windows with hardly any room.
constexpr Panels kLayouts[] = {
    {1856, 2160, 0, 0, 0, 0, 0, 0},           {1856, 2160, 472, 194, 588, 450, 1012, 494},
    {1856, 2160, 0, 194, 0, 450, 672, 640},   {2160, 1856, 525, 194, 630, 450, 1064, 494},
    {968, 2376, 0, 194, 152, 690, 546, 480},  {968, 2376, 0, 194, 0, 1600, 0, 0},
    {2160, 1856, 0, 182, 0, 131, 546, 440},   {900, 900, 400, 300, 400, 400, 600, 450},
    {900, 500, 500, 300, 500, 300, 700, 400},
};

Camera cameraFor(const Panels& p, double radius) {
    Camera c;
    c.setViewport(p.width, p.height);
    c.setInsets(p.left, p.top, p.right, p.bottom, p.cornerX, p.cornerY);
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

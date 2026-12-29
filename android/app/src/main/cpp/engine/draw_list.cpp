#include "engine/draw_list.h"

namespace theia {
namespace {
#include "engine/font_atlas.inc"
}  // namespace

const FontAtlas& labelFont() {
    static const FontAtlas font{kAtlasW, kAtlasH, kAtlas};
    return font;
}

void DrawList::begin(gpu::LineSegment* lines, gpu::Glyph* glyphs, const CameraMatrices& camera, float pxPerDp) {
    lines_ = lines;
    glyphs_ = glyphs;
    camera_ = camera;
    pxPerDp_ = pxPerDp;
    lineCount_ = glyphCount_ = 0;
}

void DrawList::segment(const Vec3f& from, const Vec3f& to, const Color& ca, const Color& cb, const LineStyle& s, float phase,
                       bool goesOn) {
    if (lineCount_ >= Renderer::kMaxLines) return;
    const Vec3f a = camera_.seenAt(from), b = camera_.seenAt(to);
    if (goesOn) lines_[lineCount_ - 1].extra.w = wentOn_ ? 3.0f : 2.0f;  // written whole: this memory is slow to read
    wentOn_ = goesOn;
    gpu::LineSegment& l = lines_[lineCount_++];
    l.a = {a.x, a.y, a.z, s.widthDp * pxPerDp_ * 0.5f};
    l.b = {b.x, b.y, b.z, s.dashDp * pxPerDp_};
    l.colorA = {ca.r, ca.g, ca.b, ca.a};
    l.colorB = {cb.r, cb.g, cb.b, cb.a};
    l.extra = {0, s.occlusion, phase, goesOn ? 1.0f : 0.0f};
}

void DrawList::line(const Vec3f& a, const Vec3f& b, const Color& ca, const Color& cb, const LineStyle& style, bool goesOn) {
    segment(a, b, ca, cb, style, 0, goesOn);
}

void DrawList::polyline(std::span<const Vec3f> p, const Vec3f& offset, const Color& from, const Color& to,
                        const LineStyle& style) {
    if (p.size() < 2) return;
    // Dashes run continuously along the projected curve.
    float phase = 0, px = 0, py = 0, depth = 0;
    bool visible = camera_.project(p[0] + offset, px, py, depth);
    for (size_t i = 1; i < p.size(); ++i) {
        const float f0 = float(i - 1) / float(p.size() - 1), f1 = float(i) / float(p.size() - 1);
        auto blend = [&](float f) {
            return Color{mix(from.r, to.r, f), mix(from.g, to.g, f), mix(from.b, to.b, f), mix(from.a, to.a, f)};
        };
        segment(p[i - 1] + offset, p[i] + offset, blend(f0), blend(f1), style, phase, i > 1);
        if (style.dashDp <= 0) continue;
        float x, y;
        const bool next = camera_.project(p[i] + offset, x, y, depth);
        if (visible && next) phase = std::fmod(phase + std::hypot(x - px, y - py), style.dashDp * pxPerDp_);
        px = x;
        py = y;
        visible = next;
    }
}

void DrawList::circle(const Vec3f& c, const Vec3f& u, const Vec3f& v, float radius, const Color& color,
                      const LineStyle& style, int segments) {
    std::vector<Vec3f> p(size_t(segments) + 1);
    for (int i = 0; i <= segments; ++i) {
        const float a = float(2.0 * kPi) * float(i) / float(segments);
        p[size_t(i)] = c + (u * std::cos(a) + v * std::sin(a)) * radius;
    }
    polyline(p, {}, color, color, style);
}

void DrawList::arrow(const Vec3f& a, const Vec3f& b, const Color& c, const LineStyle& style) {
    line(a, b, c, c, style);
    float ax, ay, bx, by, da, db;
    if (!camera_.project(a, ax, ay, da) || !camera_.project(b, bx, by, db)) return;
    const float len = std::hypot(bx - ax, by - ay);
    if (len < dp(5)) return;
    const float ux = (bx - ax) / len, uy = (by - ay) / len, h = std::min(dp(8), len * 0.5f);
    for (float side : {-1.0f, 1.0f})
        line2d(bx, by, bx - ux * h - uy * h * 0.55f * side, by - uy * h + ux * h * 0.55f * side, c, style.widthDp);
}

void DrawList::line2d(float x0, float y0, float x1, float y1, const Color& c, float widthDp) {
    if (lineCount_ >= Renderer::kMaxLines) return;
    gpu::LineSegment& l = lines_[lineCount_++];
    l.a = {x0, y0, 0, widthDp * pxPerDp_ * 0.5f};
    l.b = {x1, y1, 0, 0};
    l.colorA = l.colorB = {c.r, c.g, c.b, c.a};
    l.extra = {1, 0, 0, 0};
}

float DrawList::textWidth(std::string_view s, float sizeDp) const {
    return float(s.size()) * kAdvancePx / kFontPx * sizeDp * pxPerDp_;
}

void DrawList::text(float x, float y, std::string_view s, float sizeDp, const Color& c, Align align, float halo) {
    const float scale = sizeDp * pxPerDp_ / kFontPx;
    if (align != Align::Left) x -= textWidth(s, sizeDp) * (align == Align::Center ? 0.5f : 1.0f);
    x -= (float(kCellW) - kAdvancePx) * 0.5f * scale;
    y -= float(kCellH) * 0.5f * scale;
    for (char ch : s) {
        const int slot = int(uint8_t(ch)) - 32;
        if (slot > 0 && slot < 96 && glyphCount_ < Renderer::kMaxGlyphs) {
            gpu::Glyph& g = glyphs_[glyphCount_++];
            const float u = float(slot % kAtlasCols) * kCellW / kAtlasW, v = float(slot / kAtlasCols) * kCellH / kAtlasH;
            g.rect = {x, y, float(kCellW) * scale, float(kCellH) * scale};
            g.uv = {u, v, u + float(kCellW) / kAtlasW, v + float(kCellH) / kAtlasH};
            g.color = {c.r, c.g, c.b, c.a};
            g.halo = {halo, 2.0f * kSpreadPx * scale, 0, 0};
        }
        x += kAdvancePx * scale;
    }
}

}  // namespace theia

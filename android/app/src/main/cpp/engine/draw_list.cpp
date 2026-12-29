#include "engine/draw_list.h"

#include <utility>

namespace theia {
namespace {
#include "engine/font_atlas.inc"

Color blend(const Color& a, const Color& b, float f) { return {mix(a.r, b.r, f), mix(a.g, b.g, f), mix(a.b, b.b, f), mix(a.a, b.a, f)}; }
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

void DrawList::segment(const Vec3f& from, const Vec3f& to, const Color& ca, const Color& cb, const LineStyle& s, float& phase,
                       bool goesOn) {
    if (lineCount_ >= Renderer::kMaxLines) return;
    const auto seen = [&](const Vec3f& p) {
        Seen s;
        s.at = camera_.seenAt(p, &s.swallowed, middle_ ? *middle_ : p);
        return s;
    };
    const Seen first = goesOn ? end_ : seen(from), last = seen(to);
    end_ = last;
    float x = 0, y = 0, depth = 0;
    bool visible = s.dashDp > 0 && camera_.onDisplay(first.at, x, y, depth);
    const auto draw = [&](const Seen& a, const Seen& b, float f0, float f1) {
        if (lineCount_ >= Renderer::kMaxLines) return;
        if (goesOn) lines_[lineCount_ - 1].extra.w = wentOn_ ? 3.0f : 2.0f;  // written whole: this memory is slow to read
        wentOn_ = goesOn;
        const Color c0 = f0 > 0 ? blend(ca, cb, f0) : ca, c1 = f1 < 1 ? blend(ca, cb, f1) : cb;
        gpu::LineSegment& l = lines_[lineCount_++];
        l.a = {a.at.x, a.at.y, a.at.z, s.widthDp * pxPerDp_ * 0.5f};
        l.b = {b.at.x, b.at.y, b.at.z, s.dashDp * pxPerDp_};
        l.colorA = {c0.r, c0.g, c0.b, a.swallowed ? 0 : c0.a};
        l.colorB = {c1.r, c1.g, c1.b, b.swallowed ? 0 : c1.a};
        l.extra = {0, s.occlusion, phase, goesOn ? 1.0f : 0.0f};
        goesOn = true;
        if (s.dashDp <= 0) return;
        const float x0 = x, y0 = y;
        const bool was = std::exchange(visible, camera_.onDisplay(b.at, x, y, depth));
        if (was && visible) phase = std::fmod(phase + std::hypot(x - x0, y - y0), s.dashDp * pxPerDp_);
    };
    // Behind a black hole a straight way is seen bent: it is cut in halves until each is as straight as the display can show, and
    // until the place where the hole hides it is found. Exactly behind it a tiny piece of the way is seen all around the hole.
    const bool bent = camera_.holes[0].w > 0;
    const auto cut = [&](const auto& again, const Seen& a, const Seen& b, float f0, float f1) -> void {
        const float f = (f0 + f1) / 2;
        if (!bent || f1 - f0 < 1e-5f) return draw(a, b, f0, f1);
        const Seen middle = seen(lerp(from, to, f));
        const float away = dot(middle.at - camera_.eye, camera_.forward), pixel = camera_.pixelSize(away);
        const bool straight = length(middle.at - (a.at + b.at) * 0.5f) < 0.5f * pixel;
        if (away <= 0 || (straight && a.swallowed == b.swallowed && a.swallowed == middle.swallowed)) return draw(a, b, f0, f1);
        if (f1 - f0 < 0.02f && length(middle.at - a.at) + length(b.at - middle.at) < pixel) return draw(a, b, f0, f1);
        again(again, a, middle, f0, f);
        again(again, middle, b, f, f1);
    };
    cut(cut, first, last, 0, 1);
}

void DrawList::line(const Vec3f& a, const Vec3f& b, const Color& ca, const Color& cb, const LineStyle& style, bool goesOn) {
    float phase = 0;
    segment(a, b, ca, cb, style, phase, goesOn);
}

void DrawList::polyline(std::span<const Vec3f> p, const Vec3f& offset, const Color& from, const Color& to,
                        const LineStyle& style) {
    if (p.size() < 2) return;
    float phase = 0;  // dashes run continuously along the projected curve
    for (size_t i = 1; i < p.size(); ++i) {
        const float f0 = float(i - 1) / float(p.size() - 1), f1 = float(i) / float(p.size() - 1);
        segment(p[i - 1] + offset, p[i] + offset, blend(from, to, f0), blend(from, to, f1), style, phase, i > 1);
    }
}

void DrawList::circle(const Vec3f& c, const Vec3f& u, const Vec3f& v, float radius, const Color& color,
                      const LineStyle& style, int segments) {
    std::vector<Vec3f> p(size_t(segments) + 1);
    for (int i = 0; i <= segments; ++i) {
        const float a = float(2.0 * kPi) * float(i) / float(segments);
        p[size_t(i)] = c + (u * std::cos(a) + v * std::sin(a)) * radius;
    }
    middle_ = &c;
    polyline(p, {}, color, color, style);
    middle_ = nullptr;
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

void DrawList::line2d(float x0, float y0, float x1, float y1, const Color& c, float widthDp, bool edge) {
    if (lineCount_ >= Renderer::kMaxLines) return;
    gpu::LineSegment& l = lines_[lineCount_++];
    l.a = {x0, y0, 0, widthDp * pxPerDp_ * 0.5f};
    l.b = {x1, y1, 0, 0};
    l.colorA = l.colorB = {c.r, c.g, c.b, c.a};
    l.extra = {edge ? 1.0f : 2.0f, 0, 0, 0};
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

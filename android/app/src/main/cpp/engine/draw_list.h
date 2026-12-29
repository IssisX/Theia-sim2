// Collects world-anchored lines and signed-distance text for one frame.
#pragma once
#include <span>
#include <string_view>

#include "core/camera.h"
#include "gpu/renderer.h"

namespace theia {

const FontAtlas& labelFont();

struct Color {
    float r = 1, g = 1, b = 1, a = 1;  // display-referred sRGB, straight alpha
    Color withAlpha(float alpha) const { return {r, g, b, a * alpha}; }
};
constexpr Color rgb(uint32_t hex, float a = 1.0f) {
    return {float((hex >> 16) & 255u) / 255.0f, float((hex >> 8) & 255u) / 255.0f, float(hex & 255u) / 255.0f, a};
}

struct LineStyle {
    float widthDp = 1.5f;
    float dashDp = 0.0f;      // 0 = solid
    float occlusion = 0.85f;  // how strongly matter in front hides the line
};

enum class Align : uint8_t { Left, Center, Right };

class DrawList {
public:
    void begin(gpu::LineSegment* lines, gpu::Glyph* glyphs, const CameraMatrices& camera, float pxPerDp);

    // World space. `goesOn`: starts where the last line ended, and shares its corners there.
    void line(const Vec3f& a, const Vec3f& b, const Color& ca, const Color& cb, const LineStyle& style, bool goesOn = false);
    void polyline(std::span<const Vec3f> points, const Vec3f& offset, const Color& from, const Color& to,
                  const LineStyle& style);
    void circle(const Vec3f& center, const Vec3f& u, const Vec3f& v, float radius, const Color& c, const LineStyle& style,
                int segments = 72);
    void arrow(const Vec3f& a, const Vec3f& b, const Color& c, const LineStyle& style);

    // Display pixels.
    // Beside stars all lines have a dark `edge`, see line.vert. In the glare of the star that one leads to it would be seen itself.
    void line2d(float x0, float y0, float x1, float y1, const Color& c, float widthDp, bool edge = true);
    // `y` is the vertical center of the line of text.
    void text(float x, float y, std::string_view s, float sizeDp, const Color& c, Align align = Align::Left,
              float halo = 0.75f);
    float textWidth(std::string_view s, float sizeDp) const;

    const CameraMatrices& camera() const { return camera_; }
    float dp(float v) const { return v * pxPerDp_; }
    uint32_t lineCount() const { return lineCount_; }
    uint32_t glyphCount() const { return glyphCount_; }

private:
    // `phase`: how far into its dashes it begins, and then how far the next one does.
    void segment(const Vec3f& from, const Vec3f& to, const Color& ca, const Color& cb, const LineStyle& style, float& phase,
                 bool goesOn);

    gpu::LineSegment* lines_ = nullptr;
    gpu::Glyph* glyphs_ = nullptr;
    CameraMatrices camera_;
    float pxPerDp_ = 1;
    uint32_t lineCount_ = 0, glyphCount_ = 0;
    bool wentOn_ = false;  // whether the last line did
    struct Seen { Vec3f at; bool swallowed; } end_{};  // and how its end is seen, see CameraMatrices::seenAt()
    const Vec3f* middle_ = nullptr;  // of the circle that is being drawn: it goes aside as that does
};

// The atlas slot of the Earth symbol, usable inside label strings.
constexpr char kEarthSymbol = '\x7F';

}  // namespace theia

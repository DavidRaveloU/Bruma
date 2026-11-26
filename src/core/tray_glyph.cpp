#include "core/tray_glyph.h"

#include <algorithm>
#include <cmath>

namespace bruma::core {

namespace {

// Above this share of opacity a pixel counts as part of the drawing when measuring
// how much the icon varies; fainter edge pixels would skew it.
constexpr float kMeasureAlpha = 0.5f;
// Below it a pixel is empty.
constexpr float kEmptyAlpha = 0.004f;
// How much lightness variation makes an icon "detailed" rather than a silhouette.
constexpr float kDetailRange = 0.25f;
// The faintest the darkest part of a detailed icon is drawn, and how much of the
// rest of the range is left for the lightest.
constexpr float kFaintest = 0.30f;
// Slightly under full so the ink does not outshine the bar's own text.
constexpr float kInkStrength = 0.96f;

float Lightness(const std::uint8_t* px, float alpha) {
    // px is premultiplied B, G, R: divide the alpha back out before weighing.
    const float luma = (0.2126f * px[2] + 0.7152f * px[1] + 0.0722f * px[0]) / 255.0f;
    return std::clamp(luma / alpha, 0.0f, 1.0f);
}

} // namespace

void ToInk(std::vector<std::uint8_t>& bgra, Rgb ink) {
    float lowest = 1.0f;
    float highest = 0.0f;
    for (size_t k = 0; k + 3 < bgra.size(); k += 4) {
        const float alpha = bgra[k + 3] / 255.0f;
        if (alpha < kMeasureAlpha) continue;
        const float light = Lightness(&bgra[k], alpha);
        lowest = std::min(lowest, light);
        highest = std::max(highest, light);
    }
    const bool detailed = highest - lowest > kDetailRange;

    for (size_t k = 0; k + 3 < bgra.size(); k += 4) {
        const float alpha = bgra[k + 3] / 255.0f;
        if (alpha <= kEmptyAlpha) {
            bgra[k] = bgra[k + 1] = bgra[k + 2] = bgra[k + 3] = 0;
            continue;
        }

        float opacity = alpha;
        if (detailed) {
            const float t =
                std::clamp((Lightness(&bgra[k], alpha) - lowest) / (highest - lowest), 0.0f, 1.0f);
            opacity = alpha * (kFaintest + (1.0f - kFaintest) * t);
        }
        opacity *= kInkStrength;

        bgra[k] = static_cast<std::uint8_t>(std::lround(ink.b * opacity));
        bgra[k + 1] = static_cast<std::uint8_t>(std::lround(ink.g * opacity));
        bgra[k + 2] = static_cast<std::uint8_t>(std::lround(ink.r * opacity));
        bgra[k + 3] = static_cast<std::uint8_t>(std::lround(opacity * 255.0f));
    }
}

} // namespace bruma::core

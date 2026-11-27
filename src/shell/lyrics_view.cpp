#include "shell/lyrics_view.h"

#include <algorithm>
#include <cmath>

#include "core/lyrics.h"
#include "core/motion.h"

namespace bruma::shell {

namespace th = ui::theme;

namespace {

constexpr float kPadDip = 8.0f;
constexpr float kLineDip = 34.0f;
constexpr int kLinesEachSide = 2;
// The lines start gliding to the next one this long before it is sung.
constexpr long long kGlideMs = 380;
// What each line is drawn at, by how far it is from the one being sung.
constexpr float kOpacityNear = 0.42f;
constexpr float kOpacityFar = 0.18f;
constexpr int kPlainLines = 5;
// A line too long for the page is scaled down to this much of its size, and no further.
constexpr float kMinScale = 0.72f;
constexpr float kMeasureDip = 4000.0f;

// Where the view is, in lines: the index of the line being sung, moving on to the next
// one in the last moments before it.
float FocusLine(const std::vector<core::LyricLine>& lines, long long position) {
    const int index = core::CurrentLyricLine(lines, position);
    if (index < 0) {
        // Before the first line: it rises into place as it comes.
        if (lines.empty()) return 0.0f;
        const long long until = lines[0].timeMs - position;
        if (until >= kGlideMs) return -1.0f;
        return -1.0f + core::EaseOutCubic(1.0f - static_cast<float>(until) /
                                                     static_cast<float>(kGlideMs));
    }
    if (index + 1 >= static_cast<int>(lines.size())) return static_cast<float>(index);
    const long long until = lines[static_cast<size_t>(index) + 1].timeMs - position;
    if (until >= kGlideMs) return static_cast<float>(index);
    const float t = 1.0f - static_cast<float>(until) / static_cast<float>(kGlideMs);
    return static_cast<float>(index) + core::EaseOutCubic(t);
}

} // namespace

bool LyricsView::Create(IDWriteFactory* factory) {
    factory_ = factory;
    return MakeIslandFormat(factory, th::UiFont, 17.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_CENTER, current_) &&
           MakeIslandFormat(factory, th::UiFont, 14.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, other_) &&
           MakeIslandFormat(factory, th::UiFont, 13.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, message_);
}

bool LyricsView::Paint(ID2D1DeviceContext* context, const IslandPalette& palette,
                       const D2D1_RECT_F& area, const platform::LyricsState& state,
                       long long position, bool playing, float opacity) {
    const float kWidthDip = area.right - area.left;
    const float kHeightDip = area.bottom - area.top;
    D2D1_MATRIX_3X2_F outer;
    context->GetTransform(&outer);
    context->SetTransform(D2D1::Matrix3x2F::Translation(area.left, area.top) * outer);
    context->PushAxisAlignedClip(D2D1::RectF(0.0f, 0.0f, kWidthDip, kHeightDip),
                                 D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const float layerOpacity = opacity;
    bool animating = false;

    const float contentW = kWidthDip - 2.0f * kPadDip;
    const float centreX = kPadDip + contentW * 0.5f;
    // A line centred on `centreY`, in a box `width` wide (wider than the page when the
    // line is drawn scaled down to fit).
    const auto draw = [&](const std::wstring& text, IDWriteTextFormat* format, float centreY,
                          ID2D1Brush* brush, float width) {
        context->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format,
                          D2D1::RectF(centreX - width * 0.5f, centreY - kLineDip * 0.5f,
                                      centreX + width * 0.5f, centreY + kLineDip * 0.5f),
                          brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };
    const float middle = kHeightDip * 0.5f;

    if (state.kind != platform::LyricsState::Kind::Found || !state.lines) {
        const wchar_t* message = L"Nothing playing";
        switch (state.kind) {
        case platform::LyricsState::Kind::Fetching: message = L"Looking for the lyrics…"; break;
        case platform::LyricsState::Kind::NotFound: message = L"No lyrics for this song"; break;
        case platform::LyricsState::Kind::Failed:
            message = L"Couldn’t reach the lyrics service";
            break;
        default: break;
        }
        palette.dim->SetOpacity(layerOpacity);
        draw(message, message_.Get(), middle, palette.dim.Get(), contentW);
        palette.dim->SetOpacity(1.0f);
        context->PopAxisAlignedClip();
        context->SetTransform(outer);
        return false;
    }

    const std::vector<core::LyricLine>& lines = *state.lines;
    const int count = static_cast<int>(lines.size());

    if (!state.synced) {
        // No timing to follow: the first lines, still.
        const int shown = (std::min)(count, kPlainLines);
        const float top = middle - kLineDip * 0.5f * static_cast<float>(shown - 1);
        for (int i = 0; i < shown; ++i) {
            draw(lines[static_cast<size_t>(i)].text, other_.Get(),
                 top + kLineDip * static_cast<float>(i), palette.text.Get(), contentW);
        }
        context->PopAxisAlignedClip();
        context->SetTransform(outer);
        return false;
    }

    const float focus = FocusLine(lines, position);
    const int sung = core::CurrentLyricLine(lines, position);
    const int first = static_cast<int>(std::floor(focus)) - kLinesEachSide;
    const int last = static_cast<int>(std::floor(focus)) + 1 + kLinesEachSide;

    for (int i = (std::max)(first, 0); i <= (std::min)(last, count - 1); ++i) {
        const float offset = static_cast<float>(i) - focus; // lines from the middle, signed
        const float away = std::fabs(offset);
        const float y = middle + offset * kLineDip;
        // Full at the middle, then the near opacity one line out, and the far one beyond.
        const float centred = core::Clamp01(1.0f - away);
        const float lineOpacity =
            centred > 0.0f
                ? kOpacityNear + (1.0f - kOpacityNear) * centred
                : kOpacityNear + (kOpacityFar - kOpacityNear) * core::Clamp01(away - 1.0f);
        const std::wstring& text = lines[static_cast<size_t>(i)].text;
        if (text.empty()) continue;

        const bool focused = centred > 0.5f;
        IDWriteTextFormat* format = focused ? current_.Get() : other_.Get();

        // The line being sung is shrunk to fit rather than cut off.
        float scale = 1.0f;
        Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
        float width = contentW;
        if (focused &&
            SUCCEEDED(factory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                                 format, kMeasureDip, kLineDip, &layout))) {
            DWRITE_TEXT_METRICS metrics{};
            layout->GetMetrics(&metrics);
            if (metrics.width > contentW) scale = (std::max)(kMinScale, contentW / metrics.width);
            width = (std::min)(metrics.width, contentW / scale);
        }
        D2D1_MATRIX_3X2_F base;
        context->GetTransform(&base);
        context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(centreX, y)) * base);

        palette.text->SetOpacity(lineOpacity * layerOpacity);
        draw(text, format, y, palette.text.Get(), contentW / scale);
        palette.text->SetOpacity(1.0f);

        if (i == sung && focused) {
            // The sweep: the line again in the accent, clipped to what has been sung.
            const float progress = core::LyricLineProgress(lines, i, position);
            if (progress > 0.0f) {
                const float left = centreX - width * 0.5f;
                const D2D1_RECT_F clip = D2D1::RectF(left - 1.0f, y - kLineDip * 0.5f,
                                                     left + width * progress, y + kLineDip * 0.5f);
                context->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                palette.accent->SetOpacity(layerOpacity);
                draw(text, format, y, palette.accent.Get(), contentW / scale);
                palette.accent->SetOpacity(1.0f);
                context->PopAxisAlignedClip();
            }
        }
        context->SetTransform(base);
    }

    // It runs on while the song does, and settles with it.
    animating = playing;
    context->PopAxisAlignedClip();
    context->SetTransform(outer);
    return animating;
}

} // namespace bruma::shell

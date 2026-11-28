#include "shell/lyrics_view.h"

#include <algorithm>
#include <cmath>

#include "core/i18n.h"
#include "core/lyrics.h"
#include "core/motion.h"

namespace bruma::shell {

namespace th = ui::theme;
using core::i18n::Tr;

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
// The space between two lines, and the height of a line that is not there (before the
// first, after the last), so the stack keeps its rhythm at the ends of the song.
constexpr float kGapDip = 10.0f;
// Lines fade out over this much of the area at its top and bottom.
constexpr float kEdgeFadeDip = 40.0f;
constexpr float kVirtualLineDip = 22.0f;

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
        const wchar_t* message = Tr(L"Nothing playing");
        switch (state.kind) {
        case platform::LyricsState::Kind::Fetching: message = Tr(L"Looking for the lyrics…"); break;
        case platform::LyricsState::Kind::NotFound: message = Tr(L"No lyrics for this song"); break;
        case platform::LyricsState::Kind::Failed:
            message = Tr(L"Couldn’t reach the lyrics service");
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

    // The layouts of a song are kept while its lines and the page width stay the same.
    if (cachedLines_ != state.lines.get() || cachedWidth_ != contentW) {
        cachedLines_ = state.lines.get();
        cachedWidth_ = contentW;
        currentCache_.assign(static_cast<size_t>(count), nullptr);
        otherCache_.assign(static_cast<size_t>(count), nullptr);
    }
    // A line laid out to wrap inside the page, centred, at the size of the line being sung
    // or of the others. Null for an index outside the song.
    const auto layoutOf = [&](int index, bool current) -> IDWriteTextLayout* {
        if (index < 0 || index >= count) return nullptr;
        auto& slot = (current ? currentCache_ : otherCache_)[static_cast<size_t>(index)];
        if (!slot) {
            const std::wstring& text = lines[static_cast<size_t>(index)].text;
            if (FAILED(factory_->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()),
                                                  (current ? current_ : other_).Get(), contentW,
                                                  kHeightDip * 2.0f, &slot))) {
                return nullptr;
            }
            slot->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            slot->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        }
        return slot.Get();
    };
    const auto heightOf = [&](IDWriteTextLayout* layout) {
        if (!layout) return kVirtualLineDip;
        DWRITE_TEXT_METRICS metrics{};
        layout->GetMetrics(&metrics);
        return metrics.height;
    };

    if (!state.synced) {
        // No timing to follow: the first lines, still, as one block in the middle.
        const int shown = (std::min)(count, kPlainLines);
        float total = 0.0f;
        for (int i = 0; i < shown; ++i) total += heightOf(layoutOf(i, false)) + (i ? kGapDip : 0.0f);
        float top = middle - total * 0.5f;
        for (int i = 0; i < shown; ++i) {
            IDWriteTextLayout* layout = layoutOf(i, false);
            palette.text->SetOpacity(layerOpacity);
            if (layout) {
                context->DrawTextLayout(D2D1::Point2F(kPadDip, top), layout, palette.text.Get(),
                                        D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            palette.text->SetOpacity(1.0f);
            top += heightOf(layout) + kGapDip;
        }
        context->PopAxisAlignedClip();
        context->SetTransform(outer);
        return false;
    }

    const float focus = FocusLine(lines, position);
    const int sung = core::CurrentLyricLine(lines, position);
    const int whole = static_cast<int>(std::floor(focus));
    const int first = whole - kLinesEachSide;
    const int last = whole + 1 + kLinesEachSide;

    // How much each line is "the one being sung": 1 at the middle, 0 a line away. The
    // line's height blends between its two sizes with it, so the stack glides smoothly.
    const auto centredOf = [&](int index) {
        return core::Clamp01(1.0f - std::fabs(static_cast<float>(index) - focus));
    };
    std::vector<float> top(static_cast<size_t>(last - first + 1));
    std::vector<float> height(top.size());
    float run = 0.0f;
    for (int i = first; i <= last; ++i) {
        const size_t at = static_cast<size_t>(i - first);
        const float c = centredOf(i);
        const float other = heightOf(layoutOf(i, false));
        const float current = i >= 0 && i < count ? heightOf(layoutOf(i, true)) : other;
        height[at] = other + (current - other) * c;
        top[at] = run;
        run += height[at] + kGapDip;
    }
    // Where the middle of the focus sits in that stack: between the two lines it is moving
    // from and to.
    const float frac = focus - static_cast<float>(whole);
    const size_t from = static_cast<size_t>(whole - first);
    const float centreFrom = top[from] + height[from] * 0.5f;
    const float centreTo = top[from + 1] + height[from + 1] * 0.5f;
    const float shift = middle - (centreFrom + (centreTo - centreFrom) * frac);

    for (int i = (std::max)(first, 0); i <= (std::min)(last, count - 1); ++i) {
        const size_t at = static_cast<size_t>(i - first);
        const float away = std::fabs(static_cast<float>(i) - focus);
        const float centred = centredOf(i);
        // Full at the middle, then the near opacity one line out, and the far one beyond.
        const float lineOpacity =
            centred > 0.0f
                ? kOpacityNear + (1.0f - kOpacityNear) * centred
                : kOpacityNear + (kOpacityFar - kOpacityNear) * core::Clamp01(away - 1.0f);
        if (lines[static_cast<size_t>(i)].text.empty()) continue;

        const bool focused = centred > 0.5f;
        IDWriteTextLayout* layout = layoutOf(i, focused);
        if (!layout) continue;
        const float y = top[at] + shift;
        const D2D1_POINT_2F origin = D2D1::Point2F(kPadDip, y);

        // The lines fade out toward the top and bottom edges instead of being cut by them.
        const float middleOfLine = y + height[at] * 0.5f;
        const float edge = core::Clamp01(middleOfLine / kEdgeFadeDip) *
                           core::Clamp01((kHeightDip - middleOfLine) / kEdgeFadeDip);
        palette.text->SetOpacity(lineOpacity * edge * layerOpacity);
        context->DrawTextLayout(origin, layout, palette.text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        palette.text->SetOpacity(1.0f);

        if (i == sung && focused) {
            // The sweep: the line again in the accent, clipped to what has been sung. A line
            // that wraps is swept one row after the other, by the width of each.
            const float progress = core::LyricLineProgress(lines, i, position);
            if (progress > 0.0f) {
                UINT32 rows = 0;
                layout->GetLineMetrics(nullptr, 0, &rows);
                std::vector<DWRITE_LINE_METRICS> metrics(rows);
                layout->GetLineMetrics(metrics.data(), rows, &rows);
                struct Row { float left, right, top, bottom; };
                std::vector<Row> spans;
                float total = 0.0f;
                UINT32 position0 = 0;
                for (const DWRITE_LINE_METRICS& row : metrics) {
                    const UINT32 length = row.length - row.trailingWhitespaceLength;
                    UINT32 boxes = 0;
                    layout->HitTestTextRange(position0, length, 0.0f, 0.0f, nullptr, 0, &boxes);
                    std::vector<DWRITE_HIT_TEST_METRICS> hits(boxes);
                    if (boxes > 0 && SUCCEEDED(layout->HitTestTextRange(position0, length, 0.0f, 0.0f,
                                                                         hits.data(), boxes, &boxes))) {
                        Row span{1.0e9f, -1.0e9f, 1.0e9f, -1.0e9f};
                        for (const DWRITE_HIT_TEST_METRICS& hit : hits) {
                            span.left = (std::min)(span.left, hit.left);
                            span.right = (std::max)(span.right, hit.left + hit.width);
                            span.top = (std::min)(span.top, hit.top);
                            span.bottom = (std::max)(span.bottom, hit.top + hit.height);
                        }
                        total += span.right - span.left;
                        spans.push_back(span);
                    }
                    position0 += row.length;
                }
                float reach = progress * total;
                for (const Row& span : spans) {
                    const float rowWidth = span.right - span.left;
                    const float done = (std::min)(reach, rowWidth);
                    if (done <= 0.0f) break;
                    const D2D1_RECT_F clip =
                        D2D1::RectF(origin.x + span.left - 1.0f, origin.y + span.top,
                                    origin.x + span.left + done, origin.y + span.bottom);
                    context->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    palette.accent->SetOpacity(layerOpacity);
                    context->DrawTextLayout(origin, layout, palette.accent.Get(),
                                            D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    palette.accent->SetOpacity(1.0f);
                    context->PopAxisAlignedClip();
                    reach -= rowWidth;
                }
            }
        }
    }

    // It runs on while the song does, and settles with it.
    animating = playing;
    context->PopAxisAlignedClip();
    context->SetTransform(outer);
    return animating;
}

} // namespace bruma::shell

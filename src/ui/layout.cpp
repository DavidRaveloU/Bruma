#include "ui/layout.h"

#include "ui/theme.h"

namespace bruma::ui {

namespace {

// Left cluster pieces.
constexpr float kAccentDotRadius = 4.0f;
constexpr float kWorkspaceDotRadius = 3.0f;

// Center media block.
constexpr float kArtSize = 20.0f;
constexpr float kDotsWidth = 96.0f;
constexpr float kDotsStep = 8.0f;
constexpr int kDotsCount = 12;
constexpr int kAccentDotIndex = 8;
constexpr float kPauseSize = 22.0f;
constexpr float kPlayWidth = 18.0f;

// Clock widths: with and without the date.
constexpr float kClockFullWidth = 150.0f;
constexpr float kClockShortWidth = 90.0f;

// Space between the system pill and the clock, in gaps.
constexpr float kRightGapCount = 2.0f;

// Breakpoints in DIPs, derived from the fixed widths rather than picked by eye.
// Media plus the short clock needs 716 with the five-icon row; 740 keeps a
// cushion. Media plus the full clock needs 836; 860 does. Workspace dots cost
// 23 DIP inside the left pill and collide with nothing, so they get their own
// low breakpoint. The icons drop one at a time from the tail of the row, and the
// fifth icon costs one icon plus one gap (22 DIP), so its band sits that much
// above the four-icon one.
constexpr float kBreakMedia = 740.0f;
constexpr float kBreakClockDate = 860.0f;
constexpr float kBreakWorkspaceDots = 520.0f;
constexpr float kBreakClipboard = 320.0f;
constexpr float kBreakAllIcons = 502.0f;
constexpr float kBreakIconDrops = 480.0f;

float LeftContentWidth(const BarContent& content) {
    float width = kAccentDotRadius * 2.0f + theme::Gap;
    if (content.clipboard) width += theme::IconSize + theme::Gap;
    if (content.workspaceDots) {
        width += kWorkspaceDotRadius * 2.0f + 3.0f + theme::Gap + kWorkspaceDotRadius * 2.0f;
    }
    return width;
}

float LeftPillWidth(const BarContent& content) {
    return theme::PadX * 2.0f + LeftContentWidth(content);
}

// Width of the pill that holds `iconCount` icons; the full row is five (volume,
// network, microphone, bluetooth, settings).
float SystemPillWidth(int iconCount) {
    return theme::PadX * 2.0f + theme::IconSize * static_cast<float>(iconCount) +
           theme::Gap * static_cast<float>(iconCount - 1);
}

float MediaWidth() {
    return kArtSize + theme::Gap + kDotsWidth + theme::Gap + kPauseSize + theme::Gap +
           kPlayWidth;
}

float ClockWidth(const BarContent& content) {
    return content.clockDate ? kClockFullWidth : kClockShortWidth;
}

} // namespace

BarContent ContentForWidth(float widthDip) {
    BarContent content{};

    if (widthDip < kBreakMedia) content.media = false;
    if (widthDip < kBreakWorkspaceDots) content.workspaceDots = false;
    if (widthDip < kBreakClockDate) content.clockDate = false;
    if (widthDip < kBreakClipboard) content.clipboard = false;
    if (widthDip < kBreakClipboard) content.systemIcons = 2;
    else if (widthDip < kBreakIconDrops) content.systemIcons = 3;
    else if (widthDip < kBreakAllIcons) content.systemIcons = 4;

    return content;
}

BarLayout ComputeBarLayout(float widthDip, float heightDip) {
    (void)heightDip;

    BarLayout out{};
    out.content = ContentForWidth(widthDip);

    out.bar = D2D1::RectF(theme::BarMarginX, theme::BarMarginY,
                          widthDip - theme::BarMarginX, theme::BarMarginY + theme::BarHeight);
    out.midY = (out.bar.top + out.bar.bottom) * 0.5f;
    out.pillTop = out.midY - theme::GroupHeight * 0.5f;
    out.pillBottom = out.midY + theme::GroupHeight * 0.5f;

    // ---- Left cluster ----
    {
        const float left = out.bar.left + theme::ClusterInset;
        out.leftPill =
            D2D1::RectF(left, out.pillTop, left + LeftPillWidth(out.content), out.pillBottom);

        float cursor = out.leftPill.left + theme::PadX;
        out.accentDot = D2D1::Point2F(cursor + kAccentDotRadius, out.midY);
        cursor += kAccentDotRadius * 2.0f + theme::Gap;

        if (out.content.clipboard) {
            out.clipboard =
                D2D1::RectF(cursor, out.midY - theme::IconSize * 0.5f, cursor + theme::IconSize,
                            out.midY + theme::IconSize * 0.5f);
            cursor += theme::IconSize + theme::Gap;
        }

        if (out.content.workspaceDots) {
            out.workspaceDot[0] = D2D1::Point2F(cursor + kWorkspaceDotRadius, out.midY);
            cursor += kWorkspaceDotRadius * 2.0f + 3.0f + theme::Gap;
            out.workspaceDot[1] = D2D1::Point2F(cursor + kWorkspaceDotRadius, out.midY);
        }
    }

    // ---- Right cluster ----
    {
        float right = out.bar.right - theme::ClusterInset;

        out.power = D2D1::RectF(right - theme::PowerWidth, out.midY - theme::PowerWidth * 0.5f,
                                right, out.midY + theme::PowerWidth * 0.5f);
        right -= theme::PowerWidth + theme::Gap;

        const int icons = out.content.systemIcons;
        const float pillLeft = right - SystemPillWidth(icons);
        out.systemPill = D2D1::RectF(pillLeft, out.pillTop, right, out.pillBottom);

        out.systemIcons.x = pillLeft + theme::PadX;
        out.systemIcons.y = out.midY - theme::IconSize * 0.5f;
        out.systemIcons.size = theme::IconSize;
        out.systemIcons.gap = theme::Gap;
        out.systemIcons.count = icons;

        right = pillLeft - theme::Gap * kRightGapCount;
        out.clock = D2D1::RectF(right - ClockWidth(out.content), out.midY - 10.0f, right,
                                out.midY + 10.0f);
    }

    // ---- Center: media ----
    if (out.content.media) {
        float x = (widthDip - MediaWidth()) * 0.5f;

        out.albumArt = D2D1::RectF(x, out.midY - kArtSize * 0.5f, x + kArtSize,
                                   out.midY + kArtSize * 0.5f);
        x += kArtSize + theme::Gap;

        out.dotsX0 = x;
        out.dotsY = out.midY;
        out.dotsStep = kDotsStep;
        out.dotsRadius = 1.3f;
        out.dotsRadiusAccent = 2.2f;
        out.dotsCount = kDotsCount;
        out.dotsAccentIndex = kAccentDotIndex;
        x += kDotsWidth + theme::Gap;

        out.pauseButton = D2D1::RectF(x, out.midY - kPauseSize * 0.5f, x + kPauseSize,
                                      out.midY + kPauseSize * 0.5f);
        x += kPauseSize + theme::Gap;

        out.play = D2D1::RectF(x, out.midY - 9.0f, x + kPlayWidth, out.midY + 9.0f);
    }

    return out;
}

} // namespace bruma::ui

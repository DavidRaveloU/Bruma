#include "ui/layout.h"

#include <algorithm>

#include "ui/theme.h"

namespace bruma::ui {

namespace {

// Left cluster: accent dot + clipboard + two workspace dots.
constexpr float kAccentDotRadius = 4.0f;
constexpr float kWorkspaceDotRadius = 3.0f;
constexpr float kArtSize = 20.0f;
constexpr float kDotsWidth = 96.0f;
constexpr float kDotsStep = 8.0f;
constexpr int kDotsCount = 12;
constexpr int kAccentDotIndex = 8;
constexpr float kPauseSize = 22.0f;
constexpr float kPlayWidth = 18.0f;
constexpr float kRightGapCount = 2.0f;

float LeftPillWidth() {
    return theme::PadX * 2.0f + 8.0f + theme::Gap + theme::IconSize + theme::Gap +
           kWorkspaceDotRadius * 2.0f + 3.0f + theme::Gap + kWorkspaceDotRadius * 2.0f;
}

float SystemPillWidth(int iconCount) {
    return theme::PadX * 2.0f + theme::IconSize * static_cast<float>(iconCount) +
           theme::Gap * static_cast<float>(iconCount - 1);
}

float MediaWidth() {
    return kArtSize + theme::Gap + kDotsWidth + theme::Gap + kPauseSize + theme::Gap +
           kPlayWidth;
}

} // namespace

BarLayout ComputeBarLayout(float widthDip, float heightDip) {
    (void)heightDip;

    BarLayout out{};

    out.bar = D2D1::RectF(theme::BarMarginX, theme::BarMarginY,
                          widthDip - theme::BarMarginX, theme::BarMarginY + theme::BarHeight);
    out.midY = (out.bar.top + out.bar.bottom) * 0.5f;
    out.pillTop = out.midY - theme::GroupHeight * 0.5f;
    out.pillBottom = out.midY + theme::GroupHeight * 0.5f;

    // ---- Left cluster ----
    {
        const float left = out.bar.left + theme::ClusterInset;
        out.leftPill = D2D1::RectF(left, out.pillTop, left + LeftPillWidth(), out.pillBottom);

        float cursor = out.leftPill.left + theme::PadX;
        out.accentDot = D2D1::Point2F(cursor + kAccentDotRadius, out.midY);
        cursor += kAccentDotRadius * 2.0f + theme::Gap;

        out.clipboard =
            D2D1::RectF(cursor, out.midY - theme::IconSize * 0.5f, cursor + theme::IconSize,
                        out.midY + theme::IconSize * 0.5f);
        cursor += theme::IconSize + theme::Gap;

        out.workspaceDot[0] = D2D1::Point2F(cursor + kWorkspaceDotRadius, out.midY);
        cursor += kWorkspaceDotRadius * 2.0f + 3.0f + theme::Gap;
        out.workspaceDot[1] = D2D1::Point2F(cursor + kWorkspaceDotRadius, out.midY);
    }

    // ---- Right cluster ----
    {
        float right = out.bar.right - theme::ClusterInset;

        out.power = D2D1::RectF(right - theme::PowerWidth, out.midY - theme::PowerWidth * 0.5f,
                                right, out.midY + theme::PowerWidth * 0.5f);
        right -= theme::PowerWidth + theme::Gap;

        constexpr int kSystemIconCount = 4;
        const float pillLeft = right - SystemPillWidth(kSystemIconCount);
        out.systemPill = D2D1::RectF(pillLeft, out.pillTop, right, out.pillBottom);

        out.systemIcons.x = pillLeft + theme::PadX;
        out.systemIcons.y = out.midY - theme::IconSize * 0.5f;
        out.systemIcons.size = theme::IconSize;
        out.systemIcons.gap = theme::Gap;
        out.systemIcons.count = kSystemIconCount;

        right = pillLeft - theme::Gap * kRightGapCount;
        out.clock = D2D1::RectF(right - theme::ClockWidth, out.midY - 10.0f, right,
                                out.midY + 10.0f);
    }

    // ---- Center: media ----
    {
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

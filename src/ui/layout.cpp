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
// The media block is centred, so every DIP the right-hand pill grows costs twice
// that in width. Media plus the short clock needs 836 with the six-icon row (the
// battery and its percentage included); 860 keeps a cushion. Media plus the full
// clock needs 956; 980 does. Workspace dots cost
// 23 DIP inside the left pill and collide with nothing, so they get their own
// low breakpoint. The icons drop one at a time from the tail of the row, and each
// icon past the fourth costs one icon plus one gap (22 DIP), so its band sits that
// much above the one before.
constexpr float kBreakMedia = 860.0f;
constexpr float kBreakClockDate = 980.0f;
constexpr float kBreakWorkspaceDots = 520.0f;
constexpr float kBreakClipboard = 320.0f;
constexpr float kBreakSixIcons = 562.0f;
constexpr float kBreakAllIcons = 502.0f; // five icons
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

// Width of the pill that holds `iconCount` icons; the full row is six (volume,
// network, microphone, bluetooth, settings).
float SystemPillWidth(int iconCount, bool battery) {
    // The battery is the sixth system icon and carries its percentage.
    const float extra = battery ? kBatteryExtraDip : 0.0f;
    return theme::PadX * 2.0f + theme::IconSize * static_cast<float>(iconCount) +
           theme::Gap * static_cast<float>(iconCount - 1) + extra;
}

float MediaWidth() {
    return kArtSize + theme::Gap + kDotsWidth + theme::Gap + kPauseSize + theme::Gap +
           kPlayWidth;
}

float ClockWidth(const BarContent& content) {
    return content.clockDate ? kClockFullWidth : kClockShortWidth;
}

// How many tray slots fit left of the system icons without touching the clock,
// which has to stay clear of the media block (or of the left pill when there is no
// media). `right` is where the system pill ends.
int FitTraySlots(float widthDip, const BarContent& content, float leftPillRight, float right) {
    const float clockLimit = content.media ? (widthDip + MediaWidth()) * 0.5f + theme::Gap
                                           : leftPillRight + theme::Gap;
    const float room = right - (clockLimit + ClockWidth(content) + theme::Gap * kRightGapCount);
    const float spare = room - SystemPillWidth(content.systemIcons, content.systemIcons >= 6);
    if (spare <= 0.0f) return 0;
    return static_cast<int>(spare / (theme::IconSize + theme::Gap));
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
    else if (widthDip < kBreakSixIcons) content.systemIcons = 5;

    return content;
}

BarLayout ComputeBarLayout(float widthDip, float heightDip, int trayIcons, bool trayMore) {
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

        // Tray slots: as many icons as fit, and when some do not, the last slot
        // turns into the button that lists them all.
        int slots = 0;
        const int need = trayIcons + (trayMore ? 1 : 0);
        if (need > 0) {
            const int fit = FitTraySlots(widthDip, out.content, out.leftPill.right, right);
            if (need <= fit) {
                slots = need;
                out.trayShown = trayIcons;
                out.trayOverflow = trayMore;
            } else if (fit > 0) {
                slots = fit;
                out.trayShown = fit - 1;
                out.trayOverflow = true;
            }
        }

        const float pillLeft = right - SystemPillWidth(icons + slots, icons >= 6);
        out.systemPill = D2D1::RectF(pillLeft, out.pillTop, right, out.pillBottom);

        out.trayIcons.x = pillLeft + theme::PadX;
        out.trayIcons.y = out.midY - theme::IconSize * 0.5f;
        out.trayIcons.size = theme::IconSize;
        out.trayIcons.gap = theme::Gap;
        out.trayIcons.count = slots;

        out.systemIcons.x =
            out.trayIcons.x + static_cast<float>(slots) * (theme::IconSize + theme::Gap);
        out.systemIcons.y = out.midY - theme::IconSize * 0.5f;
        out.systemIcons.size = theme::IconSize;
        out.systemIcons.gap = theme::Gap;
        out.systemIcons.count = icons;
        if (icons >= 6) {
            out.systemIcons.wideIndex = kBatterySlotIndex;
            out.systemIcons.wideExtra = kBatteryExtraDip;
        }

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

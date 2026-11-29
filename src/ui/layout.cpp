#include "ui/layout.h"

#include "ui/theme.h"

namespace bruma::ui {

namespace {

// Left cluster pieces.
constexpr float kAvatarSize = 20.0f;
constexpr float kDesktopDotRadius = 3.5f;
constexpr float kDesktopDotGap = 8.0f;
constexpr float kAppNameMax = 180.0f;
constexpr float kAppNameMin = 48.0f;

// Center media block.
constexpr float kArtSize = 20.0f;
// The text takes what the old placeholder (dots and two buttons) took, so the
// breakpoints below still hold.
constexpr float kMediaTextWidth = kMediaTextWidthDip;
constexpr float kSourceDotsWidth = 6.0f;
constexpr float kPlayPauseSize = 22.0f;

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
constexpr float kBreakMinimal = 320.0f;
constexpr float kBreakSixIcons = 562.0f;
// The keyboard costs one icon and one gap (22 DIP), twice that in width with the island
// centred: the full clock needs 1000 with it, so 1024 keeps a cushion.
constexpr float kBreakKeyboard = 1024.0f;
// The eyedropper costs the same again.
constexpr float kBreakPicker = 1072.0f;
constexpr float kBreakAllIcons = 502.0f; // five icons
constexpr float kBreakIconDrops = 480.0f;

// Width of the pill that holds `iconCount` icons; the full row is six (volume,
// network, microphone, bluetooth, settings).
float SystemPillWidth(int iconCount, bool battery, float gap) {
    // The battery is the sixth system icon and carries its percentage.
    const float extra = battery ? kBatteryExtraDip : 0.0f;
    return theme::PadX * 2.0f + theme::IconSize * static_cast<float>(iconCount) +
           gap * static_cast<float>(iconCount - 1) + extra;
}

float MediaWidth(float textWidth = kMediaTextWidth) {
    return kArtSize + theme::Gap + textWidth + theme::Gap + kSourceDotsWidth + theme::Gap +
           kPlayPauseSize;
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
    const float spare = room - SystemPillWidth(content.systemIcons, content.batterySlot >= 0, content.iconGap);
    if (spare <= 0.0f) return 0;
    return static_cast<int>(spare / (theme::IconSize + content.iconGap));
}

float DesktopDotsWidth(int count) {
    if (count <= 0) return 0.0f;
    return static_cast<float>(count) * kDesktopDotRadius * 2.0f +
           static_cast<float>(count - 1) * kDesktopDotGap;
}

// What the left pill ends up holding: the avatar always, the desktop dots when the
// bar is wide enough for them, and the app name in whatever room is left before the
// media block (or the clock, with no media), clipped when it is longer than that.
struct LeftZone {
    float nameWidth = 0.0f; // 0 = no name shown
    int desktops = 0;
    float contentWidth = 0.0f;
};

LeftZone FitLeft(float widthDip, const BarContent& content, const LeftSpec& spec) {
    LeftZone zone;
    zone.desktops = content.workspaceDots ? std::clamp(spec.desktops, 0, kMaxDesktops) : 0;

    float fixed = kAvatarSize;
    if (zone.desktops > 0) fixed += theme::Gap + DesktopDotsWidth(zone.desktops);

    // Where the next element on the right starts, without counting the tray, which
    // yields to this pill rather than the other way round.
    const float left = theme::BarMarginX + theme::ClusterInset;
    float limit;
    if (content.media) {
        limit = (widthDip - MediaWidth()) * 0.5f - theme::Gap;
    } else {
        limit = widthDip - theme::BarMarginX - theme::ClusterInset - theme::PowerWidth -
                theme::Gap - SystemPillWidth(content.systemIcons, content.batterySlot >= 0, content.iconGap) -
                theme::Gap * kRightGapCount - ClockWidth(content) - theme::Gap;
    }
    const float room = limit - left - theme::PadX * 2.0f - fixed - theme::Gap;

    // A short name shows whole; a long one needs at least a readable stretch.
    if (spec.appNameWidth > 0.0f && room >= (std::min)(spec.appNameWidth, kAppNameMin)) {
        zone.nameWidth = (std::min)({spec.appNameWidth, kAppNameMax, room});
    }
    zone.contentWidth = fixed + (zone.nameWidth > 0.0f ? theme::Gap + zone.nameWidth : 0.0f);
    return zone;
}

} // namespace

BarContent ContentForWidth(float widthDip) {
    BarContent content{};

    if (widthDip < kBreakMedia) content.media = false;
    if (widthDip < kBreakWorkspaceDots) content.workspaceDots = false;
    if (widthDip < kBreakClockDate) content.clockDate = false;
    if (widthDip < kBreakMinimal) content.systemIcons = 2;
    else if (widthDip < kBreakIconDrops) content.systemIcons = 3;
    else if (widthDip < kBreakAllIcons) content.systemIcons = 4;
    else if (widthDip < kBreakSixIcons) content.systemIcons = 5;
    else if (widthDip < kBreakKeyboard) content.systemIcons = 6;
    else if (widthDip < kBreakPicker) content.systemIcons = 7;
    content.batterySlot = content.systemIcons >= 8 ? kBatterySlotIndexWithPicker
                          : content.systemIcons >= 7 ? kBatterySlotIndexWithKeyboard
                          : content.systemIcons >= 6 ? kBatterySlotIndex : -1;
    content.iconGap = theme::Gap;

    return content;
}

BarLayout ComputeBarLayout(float widthDip, float heightDip, int trayIcons, bool trayMore,
                           const LeftSpec& leftSpec, float idleIslandWidth, float mediaTextWidth, const SystemSpec& system) {
    (void)heightDip;

    BarLayout out{};
    out.content = ContentForWidth(widthDip);
    if (system.count >= 0) {
        out.content.systemIcons = system.count;
        out.content.batterySlot = system.batterySlot;
    }
    if (system.gap > 0.0f) out.content.iconGap = system.gap;
    if (!system.island) out.content.media = false;
    const float iconGap = out.content.iconGap;

    out.bar = D2D1::RectF(theme::BarMarginX, theme::BarMarginY,
                          widthDip - theme::BarMarginX, theme::BarMarginY + theme::BarHeight);
    out.midY = (out.bar.top + out.bar.bottom) * 0.5f;
    out.pillTop = out.midY - theme::GroupHeight * 0.5f;
    out.pillBottom = out.midY + theme::GroupHeight * 0.5f;

    // ---- Left cluster ----
    {
        const float left = out.bar.left + theme::ClusterInset;
        const LeftZone zone = FitLeft(widthDip, out.content, leftSpec);
        out.leftPill = D2D1::RectF(left, out.pillTop,
                                   left + theme::PadX * 2.0f + zone.contentWidth, out.pillBottom);

        float cursor = out.leftPill.left + theme::PadX;
        out.avatar = D2D1::RectF(cursor, out.midY - kAvatarSize * 0.5f, cursor + kAvatarSize,
                                 out.midY + kAvatarSize * 0.5f);
        cursor += kAvatarSize;

        if (zone.nameWidth > 0.0f) {
            cursor += theme::Gap;
            out.appName = D2D1::RectF(cursor, out.pillTop, cursor + zone.nameWidth, out.pillBottom);
            cursor += zone.nameWidth;
        }

        out.desktopCount = zone.desktops;
        if (zone.desktops > 0) {
            cursor += theme::Gap;
            for (int i = 0; i < zone.desktops; ++i) {
                out.desktopDot[i] = D2D1::Point2F(
                    cursor + kDesktopDotRadius +
                        static_cast<float>(i) * (kDesktopDotRadius * 2.0f + kDesktopDotGap),
                    out.midY);
            }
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

        const float pillLeft = right - SystemPillWidth(icons + slots, out.content.batterySlot >= 0, iconGap);
        out.systemPill = D2D1::RectF(pillLeft, out.pillTop, right, out.pillBottom);

        out.trayIcons.x = pillLeft + theme::PadX;
        out.trayIcons.y = out.midY - theme::IconSize * 0.5f;
        out.trayIcons.size = theme::IconSize;
        out.trayIcons.gap = iconGap;
        out.trayIcons.count = slots;

        out.systemIcons.x =
            out.trayIcons.x + static_cast<float>(slots) * (theme::IconSize + iconGap);
        out.systemIcons.y = out.midY - theme::IconSize * 0.5f;
        out.systemIcons.size = theme::IconSize;
        out.systemIcons.gap = iconGap;
        out.systemIcons.count = icons;
        if (out.content.batterySlot >= 0) {
            out.systemIcons.wideIndex = out.content.batterySlot;
            out.systemIcons.wideExtra = kBatteryExtraDip;
        }

        right = pillLeft - theme::Gap * kRightGapCount;
        out.clock = D2D1::RectF(right - ClockWidth(out.content), out.midY - 10.0f, right,
                                out.midY + 10.0f);
    }

    // ---- Center: media ----
    if (out.content.media) {
        const float idleWidth = std::clamp(idleIslandWidth, kIdleIslandMin, MediaWidth());
        out.idleIsland = D2D1::RectF((widthDip - idleWidth) * 0.5f, out.midY - kIdleIslandMin * 0.5f,
                                     (widthDip + idleWidth) * 0.5f, out.midY + kIdleIslandMin * 0.5f);
        // The text may ask for more room (a line of lyrics). Everything else is already
        // placed, so it takes what lies free between the left pill and the clock, evenly
        // on both sides to stay centred, and no more.
        float textWidth = kMediaTextWidth;
        if (mediaTextWidth > kMediaTextWidth) {
            const float centre = widthDip * 0.5f;
            const float half = (std::min)(centre - (out.leftPill.right + theme::Gap),
                                          (out.clock.left - theme::Gap) - centre);
            const float spare = half * 2.0f - MediaWidth();
            textWidth += std::clamp(mediaTextWidth - kMediaTextWidth, 0.0f, (std::max)(spare, 0.0f));
        }
        float x = (widthDip - MediaWidth(textWidth)) * 0.5f;

        out.albumArt = D2D1::RectF(x, out.midY - kArtSize * 0.5f, x + kArtSize,
                                   out.midY + kArtSize * 0.5f);
        x += kArtSize + theme::Gap;

        out.mediaText = D2D1::RectF(x, out.midY - 10.0f, x + textWidth, out.midY + 10.0f);
        x += textWidth + theme::Gap;

        out.sourceDots = D2D1::RectF(x, out.midY - 10.0f, x + kSourceDotsWidth, out.midY + 10.0f);
        x += kSourceDotsWidth + theme::Gap;

        out.playPause = D2D1::RectF(x, out.midY - kPlayPauseSize * 0.5f, x + kPlayPauseSize,
                                    out.midY + kPlayPauseSize * 0.5f);
    }

    return out;
}

} // namespace bruma::ui

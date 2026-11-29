#pragma once
#include <d2d1.h>

#include <algorithm>

namespace bruma::ui {

// A horizontally repeated row of icon slots. Placing icons through this row keeps
// the spacing formula in one place (layout.cpp) instead of duplicated in paint code.
// The battery's slot is wider than an icon: the percentage sits beside it. Only the
// settings icon comes after it: it is the fifth of six icons, the sixth of seven (the
// keyboard, the seventh, sits after the microphone when the bar is wide enough).
inline constexpr int kBatterySlotIndex = 4;
inline constexpr int kBatterySlotIndexWithKeyboard = 5;
inline constexpr int kBatterySlotIndexWithPicker = 6;
inline constexpr float kBatteryExtraDip = 38.0f;

struct IconRow {
    float x = 0.0f;
    float y = 0.0f;
    float size = 0.0f;
    float gap = 0.0f;
    int count = 0;
    // One slot can be wider (the battery's, with its percentage beside it): it takes
    // `wideExtra` more, and the slots after it shift right by that much.
    int wideIndex = -1;
    float wideExtra = 0.0f;

    D2D1_RECT_F At(int index) const {
        const bool shifted = wideIndex >= 0 && index > wideIndex;
        const float left = x + static_cast<float>(index) * (size + gap) + (shifted ? wideExtra : 0.0f);
        const float extra = index == wideIndex ? wideExtra : 0.0f;
        return D2D1::RectF(left, y, left + size + extra, y + size);
    }

    // Hit-testing uses a target larger than the glyph (Microsoft's 23 epx
    // minimum), centred on each slot so the extra area comes from the gaps.
    D2D1_RECT_F HitAt(int index, float hitSize) const {
        const D2D1_RECT_F slot = At(index);
        const float cx = (slot.left + slot.right) * 0.5f;
        const float cy = (slot.top + slot.bottom) * 0.5f;
        const float half = hitSize * 0.5f;
        // A widened slot is hit across its whole width.
        const float halfWidth = (std::max)(half, (slot.right - slot.left) * 0.5f);
        return D2D1::RectF(cx - halfWidth, cy - half, cx + halfWidth, cy + half);
    }

    int IndexAt(D2D1_POINT_2F point, float hitSize) const {
        for (int i = 0; i < count; ++i) {
            const D2D1_RECT_F hit = HitAt(i, hitSize);
            if (point.x >= hit.left && point.x <= hit.right && point.y >= hit.top &&
                point.y <= hit.bottom) {
                return i;
            }
        }
        return -1;
    }
};

// What the bar can afford to show at a given width. Elements are dropped by
// priority as space shrinks, never squeezed or overlapped.
struct BarContent {
    bool media = true;
    bool workspaceDots = true;
    bool clockDate = true;
    int systemIcons = 8;
    int batterySlot = 6;     // where the battery sits among the system icons, or -1 when it is not shown
    float iconGap = 8.0f;    // between the icons of the right pill
};

// The user's arrangement of the right pill (the settings), which replaces the width-driven default:
// how many icons it holds, where the battery sits among them, and the gap between icons (0 = the usual).
struct SystemSpec {
    int count = -1; // -1 keeps the default row for the width
    int batterySlot = -1;
    float gap = 0.0f;
    bool island = true; // false: no island at all (idle, media, timer or notice)
};

// How many virtual-desktop dots the left pill can show; more desktops than this are
// still switchable from the desktop panel, the bar just stops adding dots.
inline constexpr int kMaxDesktops = 9;

// Half the distance between two desktop dots' centres: a dot answers a click across
// all of it, so there is no dead strip between dots.
inline constexpr float kDesktopHitHalf = 7.5f;
inline constexpr float kDesktopDotRadiusHover = 8.0f;

// What the left pill is asked to hold, which the layout cannot know on its own: how
// wide the focused app's name is once drawn (the bar measures it) and how many
// desktops there are. Both are asks, not promises: the layout shrinks or drops them
// when the room is not there.
// The idle island (nothing playing) is a pill as wide as its text; `kIdleIslandMin` is the
// least it can be, and it never grows past the media block it stands in for.
inline constexpr float kIdleIslandMin = 22.0f;
// The text of the collapsed island at its usual width; `mediaTextWidth` asks for more.
inline constexpr float kMediaTextWidthDip = 108.0f;

struct LeftSpec {
    float appNameWidth = 0.0f;
    int desktops = 0;
};

// Every rect the bar paints, in DIPs. Pure math: no device, no window.
// Hidden elements are left at {0,0,0,0}: check `content` before painting.
struct BarLayout {
    BarContent content{};

    D2D1_RECT_F bar{};
    D2D1_RECT_F leftPill{};
    D2D1_RECT_F systemPill{};
    D2D1_RECT_F clock{};
    D2D1_RECT_F power{};

    // The collapsed island: the cover, one line of text and the play/pause button.
    D2D1_RECT_F albumArt{};
    D2D1_RECT_F mediaText{};
    // A thin column between the text and the button where one dot per media source
    // goes, drawn only when there are two or more.
    D2D1_RECT_F sourceDots{};
    D2D1_RECT_F playPause{};
    // The island with nothing playing: a small button at the centre of the bar.
    D2D1_RECT_F idleIsland{};

    // Left pill: the account avatar, the focused app's name (clipped to the room it
    // got; empty when there is none) and one dot per virtual desktop.
    D2D1_RECT_F avatar{};
    D2D1_RECT_F appName{};
    D2D1_POINT_2F desktopDot[kMaxDesktops]{};
    int desktopCount = 0;

    IconRow systemIcons{};

    // The tray: slots at the left end of the system pill, before the system icons.
    // The first `trayShown` hold an icon; when some did not fit, one more slot holds
    // the button that lists them all, and `trayOverflow` is set.
    IconRow trayIcons{};
    int trayShown = 0;
    bool trayOverflow = false;

    float midY = 0.0f;
    float pillTop = 0.0f;
    float pillBottom = 0.0f;
};

// Breakpoints are in DIPs, so they behave the same at 100% and 300% scaling.
BarContent ContentForWidth(float widthDip);

// `widthDip` / `heightDip` are the surface size in DIPs. `trayIcons` is how many
// tray icons the bar would like to show; it shows as many as fit beside the clock
// and the media block, and an overflow button for the rest. `trayMore` asks for
// that button even when everything fits (some icons are hidden on purpose).
// `mediaTextWidth` asks the collapsed island for a wider text (a line of lyrics): it
// grows evenly about the centre into the free room between the left pill and the clock,
// and never past it; 0, or less than the usual width, leaves it as it is.
BarLayout ComputeBarLayout(float widthDip, float heightDip, int trayIcons = 0,
                           bool trayMore = false, const LeftSpec& leftSpec = {},
                           float idleIslandWidth = kIdleIslandMin, float mediaTextWidth = 0.0f,
                           const SystemSpec& system = {});

} // namespace bruma::ui

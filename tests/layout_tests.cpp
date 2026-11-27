#include "check.h"

#include <initializer_list>

#include "ui/layout.h"
#include "ui/theme.h"

using bruma::ui::BarContent;
using bruma::ui::BarLayout;
using bruma::ui::ComputeBarLayout;
using bruma::ui::ContentForWidth;
using bruma::ui::LeftSpec;
namespace th = bruma::ui::theme;

namespace {

constexpr float kWindowHeight = 50.0f;

bool IsEmpty(const D2D1_RECT_F& rect) {
    return rect.right <= rect.left || rect.bottom <= rect.top;
}

// The invariant that matters at every width: visible pieces never overlap and
// never leave the bar. This is what "looks fine on any screen" reduces to.
void CheckInvariants(float width, const LeftSpec& spec) {
    const BarLayout layout = ComputeBarLayout(width, kWindowHeight, 0, false, spec);

    CHECK(layout.bar.right > layout.bar.left);
    CHECK(layout.leftPill.left >= layout.bar.left);
    CHECK(layout.leftPill.right <= layout.bar.right);
    CHECK(layout.pillTop > layout.bar.top);
    CHECK(layout.pillBottom < layout.bar.bottom);

    CHECK(layout.power.right <= layout.bar.right);
    CHECK(layout.systemPill.right <= layout.power.left);

    float cursor = layout.leftPill.right;

    if (layout.content.media) {
        CHECK(layout.albumArt.left >= cursor);
        cursor = layout.playPause.right;
    }

    CHECK(layout.clock.left >= cursor);
    CHECK(layout.clock.right <= layout.systemPill.left);
    CHECK(layout.systemIcons.count >= 2);
    CHECK(layout.systemIcons.count <= 8);

    for (int i = 0; i < layout.systemIcons.count; ++i) {
        const D2D1_RECT_F icon = layout.systemIcons.At(i);
        CHECK(icon.left >= layout.systemPill.left);
        CHECK(icon.right <= layout.systemPill.right);
    }

    // The left pill: avatar first, then the name, then the dots, all inside it.
    CHECK(layout.avatar.left >= layout.leftPill.left);
    CHECK(layout.avatar.right <= layout.leftPill.right);
    float next = layout.avatar.right;
    if (!IsEmpty(layout.appName)) {
        CHECK(layout.appName.left >= next);
        CHECK(layout.appName.right <= layout.leftPill.right);
        next = layout.appName.right;
    }
    for (int i = 0; i < layout.desktopCount; ++i) {
        CHECK(layout.desktopDot[i].x >= next);
        CHECK(layout.desktopDot[i].x <= layout.leftPill.right);
        next = layout.desktopDot[i].x;
    }
    CHECK(layout.desktopCount <= spec.desktops);
    CHECK(layout.content.workspaceDots || layout.desktopCount == 0);

    if (layout.content.media) {
        // The idle button sits in the middle of the bar, inside the room the island takes.
        CHECK(layout.idleIsland.left >= layout.albumArt.left);
        CHECK(layout.idleIsland.right <= layout.playPause.right);
        // Cover, text and button run left to right without touching.
        CHECK(layout.albumArt.right <= layout.mediaText.left);
        CHECK(layout.mediaText.right <= layout.sourceDots.left);
        CHECK(layout.sourceDots.right <= layout.playPause.left);
    }
}

void PropertyAcrossAllWidths() {
    // Covers 320x240 minimum windows up to 8K ultrawide, at any DPI, because
    // everything here is in DIPs.
    for (float width = 320.0f; width <= 4096.0f; width += 8.0f) {
        // No name, a short one, a long one; no desktops up to more than fit.
        for (const LeftSpec& spec : {LeftSpec{0.0f, 0}, LeftSpec{70.0f, 3}, LeftSpec{400.0f, 9},
                                     LeftSpec{120.0f, 20}}) {
            CheckInvariants(width, spec);
        }
    }
}

// The room the yellow microphone dot needs right of the island (its offset and radius, and
// a hair of air before the clock) must be there at every width where the island shows.
void MicDotKeepsItsRoom() {
    const LeftSpec spec{0.0f, 0};
    for (float width = 320.0f; width <= 4096.0f; width += 10.0f) {
        for (float asked : {0.0f, 176.0f, 400.0f, 9000.0f}) {
            const BarLayout layout = ComputeBarLayout(width, kWindowHeight, 0, false, spec, 4.0f, asked);
            if (!layout.content.media) continue;
            CHECK(layout.playPause.right + 8.0f <= layout.clock.left + 0.01f);
            CHECK(layout.albumArt.left >= layout.leftPill.right);
        }
    }
}

void MediaTextGrowsIntoFreeRoom() {
    const LeftSpec spec{0.0f, 0};
    for (float width = 860.0f; width <= 2560.0f; width += 20.0f) {
        const BarLayout usual = ComputeBarLayout(width, kWindowHeight, 0, false, spec);
        const BarLayout asked = ComputeBarLayout(width, kWindowHeight, 0, false, spec, 4.0f, 300.0f);
        const BarLayout huge = ComputeBarLayout(width, kWindowHeight, 0, false, spec, 4.0f, 9000.0f);
        const BarLayout lesser = ComputeBarLayout(width, kWindowHeight, 0, false, spec, 4.0f, 20.0f);

        // Asking for less than the usual width changes nothing.
        CHECK_NEAR(lesser.mediaText.right - lesser.mediaText.left,
                   usual.mediaText.right - usual.mediaText.left, 0.01);
        CHECK_NEAR(lesser.albumArt.left, usual.albumArt.left, 0.01);

        for (const BarLayout* layout : {&asked, &huge}) {
            // It grows, stays centred, and never touches the pills on either side.
            CHECK(layout->mediaText.right - layout->mediaText.left >=
                  usual.mediaText.right - usual.mediaText.left - 0.01f);
            CHECK_NEAR((layout->albumArt.left + layout->playPause.right) * 0.5f, width * 0.5f, 0.01);
            CHECK(layout->albumArt.left >= layout->leftPill.right);
            CHECK(layout->playPause.right <= layout->clock.left);
            CHECK(layout->mediaText.right <= layout->sourceDots.left);
            // Nothing else moved.
            CHECK_NEAR(layout->clock.left, usual.clock.left, 0.01);
            CHECK_NEAR(layout->leftPill.right, usual.leftPill.right, 0.01);
        }
        // Asked for 300, it gets 300 when the room is there, and the most it can otherwise.
        CHECK(asked.mediaText.right - asked.mediaText.left <= 300.0f + 0.01f);
        CHECK(huge.mediaText.right - huge.mediaText.left >=
              asked.mediaText.right - asked.mediaText.left - 0.01f);
        if (width >= 1500.0f) CHECK_NEAR(asked.mediaText.right - asked.mediaText.left, 300.0f, 0.01);
    }
}

void IdleIslandFollowsItsText() {
    const LeftSpec spec{0.0f, 0};
    for (float width = 860.0f; width <= 2560.0f; width += 20.0f) {
        const BarLayout asked = ComputeBarLayout(width, kWindowHeight, 0, false, spec, 120.0f);
        const BarLayout media = ComputeBarLayout(width, kWindowHeight, 0, false, spec);

        // The pill is as wide as it was asked, centred, and the default is the lesser button.
        CHECK_NEAR(asked.idleIsland.right - asked.idleIsland.left, 120.0f, 0.01);
        CHECK_NEAR((asked.idleIsland.left + asked.idleIsland.right) * 0.5f, width * 0.5f, 0.01);
        CHECK_NEAR(media.idleIsland.right - media.idleIsland.left, bruma::ui::kIdleIslandMin, 0.01);

        // Too little or too much is held to what the island block can take.
        const BarLayout tiny = ComputeBarLayout(width, kWindowHeight, 0, false, spec, 4.0f);
        CHECK_NEAR(tiny.idleIsland.right - tiny.idleIsland.left, bruma::ui::kIdleIslandMin, 0.01);
        const BarLayout huge = ComputeBarLayout(width, kWindowHeight, 0, false, spec, 5000.0f);
        CHECK(huge.idleIsland.left >= huge.albumArt.left);
        CHECK(huge.idleIsland.right <= huge.playPause.right);
        CHECK(huge.idleIsland.left >= huge.leftPill.right);
        CHECK(huge.idleIsland.right <= huge.clock.left);
    }
}

void Breakpoints() {
    // Wide: everything on.
    const BarContent wide = ContentForWidth(1920.0f);
    CHECK(wide.media);
    CHECK(wide.workspaceDots);
    CHECK(wide.clockDate);
    CHECK(wide.systemIcons == 8);

    // 1366x768 at 150% is 911 DIP: media survives, the date does not (the battery's
    // percentage took the room).
    CHECK(ContentForWidth(911.0f).media);
    CHECK(!ContentForWidth(911.0f).clockDate);

    // 1366x768 at 175% is 781 DIP: too narrow for the media block now.
    CHECK(!ContentForWidth(781.0f).media);

    // Thinnest full layout: the six-icon row with the battery pushes the full clock
    // to 980; 1600x900 at 150% (1067 DIP) still has everything.
    CHECK(ContentForWidth(980.0f).media);
    CHECK(ContentForWidth(980.0f).clockDate);
    CHECK(ContentForWidth(1067.0f).clockDate);
    CHECK(!ContentForWidth(979.0f).clockDate);

    // Media survives down to 860 with the short clock; the date is gone.
    CHECK(ContentForWidth(860.0f).media);
    CHECK(!ContentForWidth(860.0f).clockDate);
    CHECK(!ContentForWidth(859.0f).media);

    // Workspace dots have their own, much lower breakpoint.
    CHECK(ContentForWidth(600.0f).workspaceDots);
    CHECK(!ContentForWidth(519.0f).workspaceDots);

    // The fifth icon costs one icon plus one gap (22 DIP), so the band that keeps
    // the full row starts 22 DIP above the four-icon one.
    CHECK(ContentForWidth(562.0f).systemIcons == 6);
    // The keyboard joins the row once the bar has room for it.
    CHECK(ContentForWidth(1023.0f).systemIcons == 6);
    CHECK(ContentForWidth(1024.0f).systemIcons == 7);
    CHECK(ContentForWidth(1071.0f).systemIcons == 7);
    CHECK(ContentForWidth(1072.0f).systemIcons == 8);
    CHECK(ContentForWidth(561.0f).systemIcons == 5);
    CHECK(ContentForWidth(502.0f).systemIcons == 5);
    CHECK(ContentForWidth(501.0f).systemIcons == 4);

    CHECK(ContentForWidth(500.0f).systemIcons == 4);
    CHECK(ContentForWidth(400.0f).systemIcons == 3);
    CHECK(ContentForWidth(340.0f).systemIcons == 3);
    CHECK(ContentForWidth(319.0f).systemIcons == 2);
}

void MediaStaysCentred() {
    for (float width : {1920.0f, 2560.0f, 3440.0f, 3840.0f}) {
        const BarLayout layout = ComputeBarLayout(width, kWindowHeight);
        CHECK(layout.content.media);
        CHECK_NEAR((layout.albumArt.left + layout.playPause.right) * 0.5f, width * 0.5f, 0.001);
    }
}

void HitTargets() {
    // Every visible slot is hit-testable and clears the 23 epx minimum, including
    // the narrowest bar where the row is down to two icons.
    for (float width : {1920.0f, 502.0f, 319.0f}) {
        const BarLayout layout = ComputeBarLayout(width, kWindowHeight);

        for (int i = 0; i < layout.systemIcons.count; ++i) {
            const D2D1_RECT_F slot = layout.systemIcons.At(i);
            const D2D1_POINT_2F centre{(slot.left + slot.right) * 0.5f,
                                       (slot.top + slot.bottom) * 0.5f};
            CHECK(layout.systemIcons.IndexAt(centre, 26.0f) == i);

            const D2D1_RECT_F hit = layout.systemIcons.HitAt(i, 26.0f);
            CHECK(hit.right - hit.left >= 23.0f);
            CHECK(hit.bottom - hit.top >= 23.0f);
        }

        CHECK(layout.systemIcons.IndexAt(D2D1::Point2F(1.0f, 1.0f), 26.0f) == -1);
    }
}

// Tray icons grow the system pill leftwards. At every width, however many are
// asked for, the bar keeps its invariants and the tray never reaches the clock.
void TrayNeverCrowdsTheBar() {
    for (float width = 320.0f; width <= 4096.0f; width += 7.0f) {
        const BarLayout plain = ComputeBarLayout(width, kWindowHeight);
        for (int wanted : {0, 1, 3, 8, 40})
        for (bool more : {false, true}) {
            const BarLayout layout = ComputeBarLayout(width, kWindowHeight, wanted, more);

            CHECK(layout.trayShown <= wanted);
            CHECK(layout.trayShown <= layout.trayIcons.count);
            // An overflow button takes the last slot; without overflow every slot is an icon.
            // Asking for the button gets it whenever there is room for any tray slot.
            const bool crowded = layout.trayShown < wanted;
            CHECK(layout.trayOverflow == ((crowded || more) && layout.trayIcons.count > 0));
            CHECK(layout.trayIcons.count == layout.trayShown + (layout.trayOverflow ? 1 : 0));

            // The system icons stay where the pill's right end puts them, and the tray
            // sits to their left inside the pill.
            CHECK_NEAR(layout.systemPill.right, plain.systemPill.right, 0.001);
            CHECK_NEAR(layout.systemIcons.At(layout.systemIcons.count - 1).right,
                       plain.systemIcons.At(plain.systemIcons.count - 1).right, 0.001);
            if (layout.trayIcons.count > 0) {
                CHECK(layout.trayIcons.At(0).left >= layout.systemPill.left);
                CHECK(layout.trayIcons.At(layout.trayIcons.count - 1).right <=
                      layout.systemIcons.At(0).left);
            }

            // The clock keeps its place against the pill and clear of the media block.
            CHECK(layout.clock.right <= layout.systemPill.left);
            if (layout.content.media) {
                CHECK(layout.clock.left >= layout.playPause.right);
            } else {
                CHECK(layout.clock.left >= layout.leftPill.right);
            }
        }
    }
}

void TrayWithoutIconsChangesNothing() {
    for (float width : {320.0f, 502.0f, 980.0f, 1920.0f}) {
        const BarLayout plain = ComputeBarLayout(width, kWindowHeight);
        CHECK(plain.trayIcons.count == 0 && plain.trayShown == 0 && !plain.trayOverflow);
    }
    // A wide bar has room for several icons and no overflow button.
    const BarLayout wide = ComputeBarLayout(1920.0f, kWindowHeight, 6);
    CHECK(wide.trayShown == 6 && !wide.trayOverflow);
    // Hidden icons still get their button, even with no icon shown.
    const BarLayout more = ComputeBarLayout(1920.0f, kWindowHeight, 0, true);
    CHECK(more.trayShown == 0 && more.trayOverflow && more.trayIcons.count == 1);
    const BarLayout moreAndSix = ComputeBarLayout(1920.0f, kWindowHeight, 6, true);
    CHECK(moreAndSix.trayShown == 6 && moreAndSix.trayOverflow && moreAndSix.trayIcons.count == 7);
}

// With the keyboard (seven icons, from 1024 DIP) it sits right after the microphone and the
// battery moves to the sixth slot, still followed only by settings.
void KeyboardJoinsTheRowAfterTheMicrophone() {
    const BarLayout layout = ComputeBarLayout(1050.0f, kWindowHeight);
    const auto& row = layout.systemIcons;
    CHECK(row.count == 7 && row.wideIndex == 5);
    CHECK_NEAR(row.At(5).right - row.At(5).left, row.size + bruma::ui::kBatteryExtraDip, 0.001);
    CHECK(row.At(6).right <= layout.systemPill.right);
    CHECK(layout.power.left >= layout.systemPill.right);
}

// The battery is the wide fifth slot and settings follows it, so only the power
// button comes after the control centre.
void BatterySlotIsWideAndSettingsFollowsIt() {
    // Six icons: the keyboard is not there yet.
    const BarLayout layout = ComputeBarLayout(1000.0f, kWindowHeight);
    const auto& row = layout.systemIcons;
    CHECK(row.count == 6 && row.wideIndex == 4);
    const float plainWidth = row.size;
    CHECK_NEAR(row.At(4).right - row.At(4).left, plainWidth + bruma::ui::kBatteryExtraDip, 0.001);
    CHECK_NEAR(row.At(5).right - row.At(5).left, plainWidth, 0.001);
    CHECK_NEAR(row.At(5).left - row.At(4).right, row.gap, 0.001);
    CHECK(row.At(5).right <= layout.systemPill.right);
    CHECK(layout.power.left >= layout.systemPill.right);
    // The wide slot is hit across its whole width, its neighbours do not overlap it.
    const D2D1_RECT_F wideHit = row.HitAt(4, 26.0f);
    CHECK(wideHit.right - wideHit.left >= row.At(4).right - row.At(4).left - 0.001f);
    CHECK(row.HitAt(3, 26.0f).right <= wideHit.left + 6.0f);
    // Below six icons there is no battery and no wide slot.
    CHECK(ComputeBarLayout(520.0f, kWindowHeight).systemIcons.wideIndex == -1);
}

// The eyedropper (eight icons, from 1072 DIP) follows the keyboard; the battery is the seventh.
void PickerJoinsTheRowAfterTheKeyboard() {
    const BarLayout layout = ComputeBarLayout(1920.0f, kWindowHeight);
    const auto& row = layout.systemIcons;
    CHECK(row.count == 8 && row.wideIndex == 6);
    CHECK_NEAR(row.At(6).right - row.At(6).left, row.size + bruma::ui::kBatteryExtraDip, 0.001);
    CHECK(row.At(7).right <= layout.systemPill.right);
    CHECK(layout.power.left >= layout.systemPill.right);
}

} // namespace

void RunLayoutTests() {
    BatterySlotIsWideAndSettingsFollowsIt();
    KeyboardJoinsTheRowAfterTheMicrophone();
    PickerJoinsTheRowAfterTheKeyboard();
    PropertyAcrossAllWidths();
    Breakpoints();
    MicDotKeepsItsRoom();
    MediaTextGrowsIntoFreeRoom();
    IdleIslandFollowsItsText();
    MediaStaysCentred();
    HitTargets();
    TrayNeverCrowdsTheBar();
    TrayWithoutIconsChangesNothing();
}

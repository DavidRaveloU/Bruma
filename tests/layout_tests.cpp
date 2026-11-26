#include "check.h"

#include <initializer_list>

#include "ui/layout.h"
#include "ui/theme.h"

using bruma::ui::BarContent;
using bruma::ui::BarLayout;
using bruma::ui::ComputeBarLayout;
using bruma::ui::ContentForWidth;
namespace th = bruma::ui::theme;

namespace {

constexpr float kWindowHeight = 50.0f;

bool IsEmpty(const D2D1_RECT_F& rect) {
    return rect.right <= rect.left || rect.bottom <= rect.top;
}

// The invariant that matters at every width: visible pieces never overlap and
// never leave the bar. This is what "looks fine on any screen" reduces to.
void CheckInvariants(float width) {
    const BarLayout layout = ComputeBarLayout(width, kWindowHeight);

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
        cursor = layout.play.right;
    }

    CHECK(layout.clock.left >= cursor);
    CHECK(layout.clock.right <= layout.systemPill.left);
    CHECK(layout.systemIcons.count >= 2);
    CHECK(layout.systemIcons.count <= 5);

    for (int i = 0; i < layout.systemIcons.count; ++i) {
        const D2D1_RECT_F icon = layout.systemIcons.At(i);
        CHECK(icon.left >= layout.systemPill.left);
        CHECK(icon.right <= layout.systemPill.right);
    }

    if (layout.content.clipboard) {
        CHECK(!IsEmpty(layout.clipboard));
        CHECK(layout.clipboard.right <= layout.leftPill.right);
    }

    if (layout.content.media) {
        CHECK(layout.dotsCount > 0);
        CHECK(layout.dotsAccentIndex < layout.dotsCount);
        const float last =
            layout.dotsX0 + static_cast<float>(layout.dotsCount - 1) * layout.dotsStep;
        CHECK(last < layout.pauseButton.left);
        CHECK(layout.pauseButton.right <= layout.play.left);
    }
}

void PropertyAcrossAllWidths() {
    // Covers 320x240 minimum windows up to 8K ultrawide, at any DPI, because
    // everything here is in DIPs.
    for (float width = 320.0f; width <= 4096.0f; width += 8.0f) {
        CheckInvariants(width);
    }
}

void Breakpoints() {
    // Wide: everything on.
    const BarContent wide = ContentForWidth(1920.0f);
    CHECK(wide.media);
    CHECK(wide.workspaceDots);
    CHECK(wide.clipboard);
    CHECK(wide.clockDate);
    CHECK(wide.systemIcons == 5);

    // 1366x768 at 150% is 911 DIP: still everything.
    CHECK(ContentForWidth(911.0f).media);
    CHECK(ContentForWidth(911.0f).clockDate);

    // 1366x768 at 175% is 781 DIP: media survives, the date does not.
    CHECK(ContentForWidth(781.0f).media);
    CHECK(!ContentForWidth(781.0f).clockDate);

    // Thinnest full layout: the five-icon row pushes the full clock to 860, so
    // 1280x720 at 150% (853 DIP) keeps the media but loses the date.
    CHECK(ContentForWidth(860.0f).media);
    CHECK(ContentForWidth(860.0f).clockDate);
    CHECK(!ContentForWidth(853.0f).clockDate);

    // Media survives down to 740 with the short clock; the date is gone.
    CHECK(ContentForWidth(740.0f).media);
    CHECK(!ContentForWidth(740.0f).clockDate);
    CHECK(!ContentForWidth(739.0f).media);

    // Workspace dots have their own, much lower breakpoint.
    CHECK(ContentForWidth(600.0f).workspaceDots);
    CHECK(!ContentForWidth(519.0f).workspaceDots);

    // The fifth icon costs one icon plus one gap (22 DIP), so the band that keeps
    // the full row starts 22 DIP above the four-icon one.
    CHECK(ContentForWidth(502.0f).systemIcons == 5);
    CHECK(ContentForWidth(501.0f).systemIcons == 4);

    // The clipboard never collides, so it survives almost to the end.
    CHECK(ContentForWidth(500.0f).systemIcons == 4);
    CHECK(ContentForWidth(400.0f).clipboard);
    CHECK(ContentForWidth(400.0f).systemIcons == 3);
    CHECK(ContentForWidth(340.0f).systemIcons == 3);
    CHECK(ContentForWidth(340.0f).clipboard);
    CHECK(ContentForWidth(319.0f).systemIcons == 2);
    CHECK(!ContentForWidth(319.0f).clipboard);
}

void MediaStaysCentred() {
    for (float width : {1920.0f, 2560.0f, 3440.0f, 3840.0f}) {
        const BarLayout layout = ComputeBarLayout(width, kWindowHeight);
        CHECK(layout.content.media);
        CHECK_NEAR((layout.albumArt.left + layout.play.right) * 0.5f, width * 0.5f, 0.001);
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
                CHECK(layout.clock.left >= layout.play.right);
            } else {
                CHECK(layout.clock.left >= layout.leftPill.right);
            }
        }
    }
}

void TrayWithoutIconsChangesNothing() {
    for (float width : {320.0f, 502.0f, 860.0f, 1920.0f}) {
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

} // namespace

void RunLayoutTests() {
    PropertyAcrossAllWidths();
    Breakpoints();
    MediaStaysCentred();
    HitTargets();
    TrayNeverCrowdsTheBar();
    TrayWithoutIconsChangesNothing();
}

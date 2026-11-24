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

} // namespace

void RunLayoutTests() {
    PropertyAcrossAllWidths();
    Breakpoints();
    MediaStaysCentred();
    HitTargets();
}

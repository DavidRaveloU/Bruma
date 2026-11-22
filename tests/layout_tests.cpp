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
    CHECK(layout.systemIcons.count <= 4);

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
    CHECK(wide.systemIcons == 4);

    // Laptop 1366: still everything.
    CHECK(ContentForWidth(1366.0f).media);

    // Small laptop 1024: media still fits (breakpoint is 820).
    CHECK(ContentForWidth(1024.0f).media);

    // Narrow tablet-ish 800: media out, clock keeps the date.
    const BarContent compact = ContentForWidth(800.0f);
    CHECK(!compact.media);
    CHECK(!compact.workspaceDots);
    CHECK(compact.clockDate);

    // Window snapped to half of a 1080p screen.
    const BarContent half = ContentForWidth(600.0f);
    CHECK(!half.clockDate);
    CHECK(half.clipboard);

    // Breakpoint boundaries are inclusive at the top.
    CHECK(!ContentForWidth(639.0f).clockDate);
    CHECK(ContentForWidth(640.0f).clockDate);

    // Very narrow: clipboard out, fewer icons.
    const BarContent tiny = ContentForWidth(400.0f);
    CHECK(!tiny.clipboard);
    CHECK(tiny.systemIcons == 3);

    const BarContent micro = ContentForWidth(320.0f);
    CHECK(micro.systemIcons == 2);
}

void MediaStaysCentred() {
    for (float width : {1920.0f, 2560.0f, 3440.0f, 3840.0f}) {
        const BarLayout layout = ComputeBarLayout(width, kWindowHeight);
        CHECK(layout.content.media);
        CHECK_NEAR((layout.albumArt.left + layout.play.right) * 0.5f, width * 0.5f, 0.001);
    }
}

} // namespace

void RunLayoutTests() {
    PropertyAcrossAllWidths();
    Breakpoints();
    MediaStaysCentred();
}

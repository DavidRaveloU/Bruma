#include "check.h"

#include "ui/layout.h"
#include "ui/theme.h"

using bruma::ui::BarLayout;
using bruma::ui::ComputeBarLayout;
namespace th = bruma::ui::theme;

namespace {

constexpr float kWide = 1920.0f;
constexpr float kNarrow = 900.0f;
constexpr float kWindowHeight = 50.0f;

void WideLayout() {
    const BarLayout layout = ComputeBarLayout(kWide, kWindowHeight);

    CHECK(layout.bar.left == th::BarMarginX);
    CHECK(layout.bar.right == kWide - th::BarMarginX);
    CHECK(layout.bar.top >= 0.0f);
    CHECK(layout.bar.bottom <= kWindowHeight);

    CHECK(layout.leftPill.left == layout.bar.left + th::ClusterInset);
    CHECK(layout.systemPill.right <= layout.bar.right - th::ClusterInset);
    CHECK_NEAR(layout.power.right, layout.bar.right - th::ClusterInset, 0.001);
    CHECK(layout.power.left >= layout.systemPill.right);

    CHECK(layout.clock.right <= layout.systemPill.left - th::Gap);
    CHECK(layout.leftPill.right < layout.albumArt.left);

    CHECK(layout.pillTop > layout.bar.top);
    CHECK(layout.pillBottom < layout.bar.bottom);

    CHECK(layout.systemIcons.count == 4);
    CHECK(layout.systemIcons.At(0).left >= layout.systemPill.left + th::PadX - 0.001);
    CHECK(layout.systemIcons.At(3).right <= layout.systemPill.right - th::PadX + 0.001);

    // Media block is centred in the surface.
    CHECK_NEAR((layout.albumArt.left + layout.play.right) * 0.5f, kWide * 0.5f, 0.001);

    CHECK(layout.dotsCount > 0);
    CHECK(layout.dotsAccentIndex >= 0);
    CHECK(layout.dotsAccentIndex < layout.dotsCount);
}

void NarrowLayout() {
    const BarLayout layout = ComputeBarLayout(kNarrow, kWindowHeight);
    CHECK(layout.clock.left > layout.leftPill.right);
    CHECK(layout.albumArt.left > layout.leftPill.right);
    CHECK(layout.systemPill.left > layout.albumArt.right);
}

void DotsFitInsideMedia() {
    const BarLayout layout = ComputeBarLayout(kWide, kWindowHeight);
    const float last = layout.dotsX0 + static_cast<float>(layout.dotsCount - 1) * layout.dotsStep;
    CHECK(last < layout.pauseButton.left);
    CHECK(layout.pauseButton.right <= layout.play.left);
}

} // namespace

void RunLayoutTests() {
    WideLayout();
    NarrowLayout();
    DotsFitInsideMedia();
}

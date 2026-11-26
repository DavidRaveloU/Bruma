#include "check.h"

#include <initializer_list>

#include "ui/account_panel_layout.h"

using bruma::ui::AccountPanelLayout;
using bruma::ui::ComputeAccountPanelLayout;

namespace {

bool Inside(const D2D1_RECT_F& r, const AccountPanelLayout& l) {
    return r.left >= 0.0f && r.top >= 0.0f && r.right <= l.widthDip && r.bottom <= l.heightDip &&
           r.right > r.left && r.bottom > r.top;
}

bool Disjoint(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
}

} // namespace

void RunAccountPanelLayoutTests() {
    const AccountPanelLayout layout = ComputeAccountPanelLayout();

    for (const D2D1_RECT_F* rect : {&layout.banner, &layout.avatar, &layout.name, &layout.handle,
                                    &layout.accountChip, &layout.deviceChip, &layout.button}) {
        CHECK(Inside(*rect, layout));
    }

    // The avatar overlaps the banner's lower edge and is round (square box).
    CHECK(layout.avatar.top < layout.banner.bottom);
    CHECK(layout.avatar.bottom > layout.banner.bottom);
    CHECK(layout.avatar.right - layout.avatar.left == layout.avatar.bottom - layout.avatar.top);

    // Everything below the avatar is stacked in order and does not overlap.
    CHECK(layout.name.top >= layout.avatar.bottom);
    CHECK(layout.handle.top >= layout.name.bottom);
    CHECK(layout.accountChip.top >= layout.handle.bottom);
    CHECK(layout.button.top >= layout.accountChip.bottom);
    CHECK(Disjoint(layout.accountChip, layout.deviceChip));
    CHECK(Disjoint(layout.name, layout.button));

    // The chips share one row, and the computer's name gets the wider one.
    CHECK(layout.accountChip.top == layout.deviceChip.top);
    CHECK(layout.deviceChip.right - layout.deviceChip.left >
          layout.accountChip.right - layout.accountChip.left);
}

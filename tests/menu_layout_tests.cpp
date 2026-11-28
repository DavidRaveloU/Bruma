#include "check.h"

#include "ui/menu_layout.h"

using namespace bruma::ui;

void RunMenuLayoutTests() {
    // No rows, no menu.
    CHECK(ComputeMenuLayout({}, 100.0f).widthDip == 0.0f);
    {
        // The compact density is strictly tighter than the roomy one, row for row.
        const std::vector<MenuRowSpec> specs = {{false, true}, {true, true}, {false, true}};
        const MenuLayout roomy = ComputeMenuLayout(specs, 90.0f);
        const MenuLayout tight = ComputeMenuLayout(specs, 90.0f, true);
        CHECK(tight.heightDip < roomy.heightDip && tight.widthDip < roomy.widthDip);
        CHECK(tight.rows[0].bottom - tight.rows[0].top == kMenuCompactRowHDip);
        CHECK(tight.RowAt(20.0f, tight.rows[2].top + 2.0f) == 2 && tight.RowAt(20.0f, tight.rows[1].top + 2.0f) == -1);
    }

    // Open / separator / Keep / separator / Close.
    std::vector<MenuRowSpec> specs(5);
    specs[1].separator = true;
    specs[3].separator = true;
    const MenuLayout layout = ComputeMenuLayout(specs, 90.0f);
    CHECK(layout.rows.size() == 5);
    CHECK_NEAR(layout.widthDip, kMenuMinWDip, 0.01f); // a short label does not narrow the menu
    CHECK_NEAR(layout.heightDip, 2 * kMenuPadDip + 3 * kMenuRowHDip + 2 * kMenuSeparatorHDip, 0.01f);
    CHECK_NEAR(layout.rows[0].top, kMenuPadDip, 0.01f);
    for (size_t i = 1; i < 5; ++i) CHECK_NEAR(layout.rows[i].top, layout.rows[i - 1].bottom, 0.01f);
    CHECK_NEAR(layout.rows[4].bottom + kMenuPadDip, layout.heightDip, 0.01f);
    CHECK_NEAR(layout.rows[0].left, kMenuPadDip, 0.01f);
    CHECK_NEAR(layout.rows[0].right, layout.widthDip - kMenuPadDip, 0.01f);

    // A long label widens it, with the inset and padding on both sides.
    const MenuLayout wide = ComputeMenuLayout(specs, 300.0f);
    CHECK_NEAR(wide.widthDip, 300.0f + 2 * kMenuInsetDip + 2 * kMenuPadDip, 0.01f);

    // Hit testing: rows are rows, separators, padding and the outside are nothing.
    CHECK(layout.RowAt(50.0f, (layout.rows[0].top + layout.rows[0].bottom) / 2.0f) == 0);
    CHECK(layout.RowAt(50.0f, (layout.rows[2].top + layout.rows[2].bottom) / 2.0f) == 2);
    CHECK(layout.RowAt(50.0f, (layout.rows[4].top + layout.rows[4].bottom) / 2.0f) == 4);
    CHECK(layout.RowAt(50.0f, (layout.rows[1].top + layout.rows[1].bottom) / 2.0f) == -1);
    CHECK(layout.RowAt(50.0f, 2.0f) == -1);
    CHECK(layout.RowAt(-1.0f, 40.0f) == -1);
    CHECK(layout.RowAt(layout.widthDip + 1.0f, 40.0f) == -1);
    CHECK(layout.RowAt(50.0f, layout.heightDip + 5.0f) == -1);

    // A disabled row is not selectable.
    specs[2].enabled = false;
    const MenuLayout disabled = ComputeMenuLayout(specs, 90.0f);
    CHECK(disabled.RowAt(50.0f, (disabled.rows[2].top + disabled.rows[2].bottom) / 2.0f) == -1);
    CHECK(disabled.RowAt(50.0f, (disabled.rows[0].top + disabled.rows[0].bottom) / 2.0f) == 0);

    // Arrow keys skip separators and disabled rows, and wrap.
    CHECK(NextSelectable(specs, -1, 1) == 0);
    CHECK(NextSelectable(specs, 0, 1) == 4);
    CHECK(NextSelectable(specs, 4, 1) == 0);
    CHECK(NextSelectable(specs, 0, -1) == 4);
    CHECK(NextSelectable(specs, 4, -1) == 0);
    CHECK(NextSelectable(specs, -1, -1) == 4);
    CHECK(NextSelectable({}, -1, 1) == -1);
    std::vector<MenuRowSpec> none(2);
    none[0].separator = true;
    none[1].enabled = false;
    CHECK(NextSelectable(none, -1, 1) == -1);
    CHECK(NextSelectable(none, 0, -1) == -1);
}

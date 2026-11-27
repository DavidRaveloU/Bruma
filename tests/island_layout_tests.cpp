#include "check.h"

#include "ui/island_layout.h"
#include "ui/media_panel_layout.h"

using bruma::ui::ComputeIslandLayout;
using bruma::ui::IslandLayout;
using bruma::ui::kMaxIslandTabs;

void RunIslandLayoutTests() {
    // The frame and the media page agree on the width.
    CHECK(bruma::ui::kIslandWidthDip == bruma::ui::kMediaPanelWidthDip);

    // One widget: no tab row, the page is the whole panel.
    const IslandLayout single = ComputeIslandLayout(1, 300.0f);
    CHECK(single.tabCount == 0);
    CHECK(single.pageTop == 0.0f);
    CHECK(single.heightDip == 300.0f);

    // Two or more: a centred row of equal tabs above the page, in order, apart.
    for (int pages = 2; pages <= 9; ++pages) {
        const IslandLayout layout = ComputeIslandLayout(pages, 250.0f);
        CHECK(layout.tabCount == (pages < kMaxIslandTabs ? pages : kMaxIslandTabs));
        CHECK(layout.pageTop > 0.0f);
        CHECK(layout.heightDip == layout.pageTop + 250.0f);
        for (int i = 0; i < layout.tabCount; ++i) {
            const D2D1_RECT_F& tab = layout.tab[i];
            CHECK(tab.left >= 0.0f && tab.right <= layout.widthDip);
            CHECK(tab.top >= 0.0f && tab.bottom <= layout.pageTop);
            CHECK((tab.right - tab.left) == (layout.tab[0].right - layout.tab[0].left));
            if (i > 0) CHECK(layout.tab[i - 1].right < tab.left);
        }
        const float centre = (layout.tab[0].left + layout.tab[layout.tabCount - 1].right) * 0.5f;
        CHECK(centre > layout.widthDip * 0.5f - 0.001f && centre < layout.widthDip * 0.5f + 0.001f);
    }

    // The page height changes the panel height and nothing above it.
    const IslandLayout a = ComputeIslandLayout(2, 200.0f);
    const IslandLayout b = ComputeIslandLayout(2, 320.0f);
    CHECK(b.heightDip - a.heightDip == 120.0f);
    CHECK(a.pageTop == b.pageTop);
    CHECK(a.tab[0].left == b.tab[0].left);

    // A page left out of the row has no tab, the rest stay centred and in order; with one
    // left there is no row at all.
    const IslandLayout noMusic = ComputeIslandLayout(4, 250.0f, 0b1110u);
    CHECK(noMusic.tab[0].right == noMusic.tab[0].left);
    CHECK(noMusic.tab[1].left < noMusic.tab[2].left && noMusic.tab[2].left < noMusic.tab[3].left);
    CHECK((noMusic.tab[1].left + noMusic.tab[3].right) * 0.5f == noMusic.widthDip * 0.5f);
    CHECK(ComputeIslandLayout(4, 250.0f, 0b0100u).tabCount == 0);
    CHECK(ComputeIslandLayout(4, 250.0f, 0b0100u).pageTop == 0.0f);

    // Nonsense counts fall back to no tabs.
    CHECK(ComputeIslandLayout(0, 100.0f).tabCount == 0);
    CHECK(ComputeIslandLayout(-1, 100.0f).tabCount == 0);
}

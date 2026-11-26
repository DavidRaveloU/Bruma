#include "check.h"

#include <initializer_list>

#include "ui/media_panel_layout.h"

using bruma::ui::ComputeMediaPanelLayout;
using bruma::ui::kMaxMediaChips;
using bruma::ui::MediaPanelLayout;

namespace {

bool Inside(const D2D1_RECT_F& r, const MediaPanelLayout& l) {
    return r.left >= 0.0f && r.top >= 0.0f && r.right <= l.widthDip && r.bottom <= l.heightDip &&
           r.right > r.left && r.bottom > r.top;
}

bool Disjoint(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
}

void CheckOneSource() {
    const MediaPanelLayout l = ComputeMediaPanelLayout(1);

    for (const D2D1_RECT_F& rect : {l.cover, l.title, l.artist, l.track, l.elapsed, l.total,
                                    l.previous, l.playPause, l.next}) {
        CHECK(Inside(rect, l));
    }

    // The cover is square and centred, and the text hangs under it, in order.
    CHECK((l.cover.right - l.cover.left) == (l.cover.bottom - l.cover.top));
    CHECK(((l.cover.left + l.cover.right) * 0.5f) == l.widthDip * 0.5f);
    CHECK(l.title.top >= l.cover.bottom);
    CHECK(l.artist.top >= l.title.bottom);

    // Rows stack top to bottom: text, progress, times, controls.
    CHECK(l.track.top >= l.artist.bottom);
    CHECK(l.elapsed.top >= l.track.bottom);
    CHECK(l.previous.top >= l.elapsed.bottom);
    CHECK(l.playPause.top >= l.elapsed.bottom);
    CHECK(l.next.top >= l.elapsed.bottom);

    // The two times do not collide, and the three buttons are separate, in order,
    // with the main one the largest and the group centred.
    CHECK(Disjoint(l.elapsed, l.total));
    CHECK(Disjoint(l.previous, l.playPause));
    CHECK(Disjoint(l.playPause, l.next));
    CHECK(l.previous.right <= l.playPause.left && l.playPause.right <= l.next.left);
    CHECK((l.playPause.right - l.playPause.left) > (l.previous.right - l.previous.left));
    const float centre = (l.previous.left + l.next.right) * 0.5f;
    CHECK(centre > l.widthDip * 0.5f - 0.001f && centre < l.widthDip * 0.5f + 0.001f);

    // A single source needs no choosing, so there is no footer and no room for one.
    CHECK(l.chipCount == 0);
    CHECK(l.heightDip < ComputeMediaPanelLayout(2).heightDip);
}

void CheckSeveralSources() {
    const MediaPanelLayout one = ComputeMediaPanelLayout(1);
    for (int sources = 2; sources <= 7; ++sources) {
        const MediaPanelLayout l = ComputeMediaPanelLayout(sources);
        // One chip per source, up to the most the footer lists.
        CHECK(l.chipCount == (sources < kMaxMediaChips ? sources : kMaxMediaChips));
        // The panel above the footer does not move.
        CHECK(l.playPause.top == one.playPause.top);
        for (int i = 0; i < l.chipCount; ++i) {
            CHECK(Inside(l.chip[i], l));
            CHECK(l.chip[i].top >= l.playPause.bottom);
            CHECK((l.chip[i].right - l.chip[i].left) == (l.chip[0].right - l.chip[0].left));
            if (i > 0) CHECK(l.chip[i - 1].right <= l.chip[i].left);
        }
    }
}

} // namespace

void RunMediaPanelLayoutTests() {
    CheckOneSource();
    CheckSeveralSources();
    // Nonsense counts fall back to no footer.
    CHECK(ComputeMediaPanelLayout(0).chipCount == 0);
    CHECK(ComputeMediaPanelLayout(-3).chipCount == 0);
}

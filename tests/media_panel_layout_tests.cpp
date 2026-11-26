#include "check.h"

#include <initializer_list>

#include "ui/media_panel_layout.h"

using bruma::ui::ComputeMediaPanelLayout;
using bruma::ui::MediaPanelLayout;

namespace {

bool Inside(const D2D1_RECT_F& r, const MediaPanelLayout& l) {
    return r.left >= 0.0f && r.top >= 0.0f && r.right <= l.widthDip && r.bottom <= l.heightDip &&
           r.right > r.left && r.bottom > r.top;
}

bool Disjoint(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
}

} // namespace

void RunMediaPanelLayoutTests() {
    const MediaPanelLayout l = ComputeMediaPanelLayout();

    for (const D2D1_RECT_F& rect : {l.cover, l.title, l.artist, l.track, l.elapsed, l.total,
                                    l.previous, l.playPause, l.next}) {
        CHECK(Inside(rect, l));
    }

    // The cover is square, the text sits beside it and never over it.
    CHECK((l.cover.right - l.cover.left) == (l.cover.bottom - l.cover.top));
    CHECK(l.title.left >= l.cover.right);
    CHECK(l.artist.left >= l.cover.right);
    CHECK(l.artist.top >= l.title.bottom);

    // Rows stack top to bottom: cover, progress, times, controls.
    CHECK(l.track.top >= l.cover.bottom);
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
}

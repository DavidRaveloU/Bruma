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

    // The cover is square, at the left, with the title and artist beside it, in order.
    CHECK((l.cover.right - l.cover.left) == (l.cover.bottom - l.cover.top));
    CHECK(l.title.left >= l.cover.right && l.artist.left >= l.cover.right);
    CHECK(l.artist.top >= l.title.bottom);
    CHECK(l.title.top >= l.cover.top && l.artist.bottom <= l.cover.bottom);
    // The spectrum sits at the right of the header, clear of the text and the cover.
    CHECK(Inside(l.spectrum, l));
    CHECK(Disjoint(l.spectrum, l.title) && Disjoint(l.spectrum, l.artist) && Disjoint(l.spectrum, l.cover));
    CHECK(l.title.right <= l.spectrum.left && l.artist.right <= l.spectrum.left);

    // Rows stack top to bottom: header, one line of progress, controls.
    CHECK(l.elapsed.top >= l.cover.bottom);
    CHECK(l.track.top >= l.cover.bottom);
    CHECK(l.previous.top >= l.elapsed.bottom);
    CHECK(l.playPause.top >= l.elapsed.bottom);
    CHECK(l.next.top >= l.elapsed.bottom);

    // The progress line reads time played, track, time left, with no overlap.
    CHECK(l.elapsed.right <= l.track.left && l.track.right <= l.total.left);
    CHECK(Disjoint(l.elapsed, l.total));
    CHECK(Disjoint(l.elapsed, l.track) && Disjoint(l.track, l.total));

    // The heart sits at the left end of the row, clear of shuffle.
    CHECK(Inside(l.heart, l) && l.heart.right <= l.shuffle.left);
    CHECK_NEAR(l.heart.top, l.lyricsToggle.top, 0.001);

    // Shuffle and repeat flank the three buttons, apart from them and from the lyrics button.
    CHECK(Inside(l.shuffle, l) && Inside(l.repeat, l));
    CHECK(l.shuffle.right <= l.previous.left && l.next.right <= l.repeat.left);
    CHECK(l.repeat.right <= l.lyricsToggle.left);
    CHECK(Disjoint(l.shuffle, l.lyricsToggle) && Disjoint(l.repeat, l.lyricsToggle));
    CHECK_NEAR((l.shuffle.left + l.repeat.right) * 0.5f, l.widthDip * 0.5f, 0.001);

    // The three buttons are separate, in order, with the main one the largest and the
    // group centred.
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
            // Round buttons: square, from the left, not stretched across the panel.
            CHECK_NEAR(l.chip[i].right - l.chip[i].left, l.chip[i].bottom - l.chip[i].top, 0.001);
            CHECK(l.chip[i].right - l.chip[i].left < 48.0f);
            CHECK(l.chip[0].left < l.widthDip * 0.25f);
            CHECK_NEAR(l.chip[i].right - l.chip[i].left, l.chip[0].right - l.chip[0].left, 0.001);
            if (i > 0) CHECK(l.chip[i - 1].right <= l.chip[i].left);
        }
    }
}

} // namespace

void CheckTrackGrab() {
    const MediaPanelLayout l = ComputeMediaPanelLayout(1);
    // The grab area wraps the thin track and stays inside the panel and clear of the
    // buttons below it.
    CHECK(l.trackHit.left < l.track.left && l.trackHit.right > l.track.right);
    CHECK(l.trackHit.top < l.track.top && l.trackHit.bottom > l.track.bottom);
    CHECK(Inside(l.trackHit, l));
    CHECK(Disjoint(l.trackHit, l.playPause));
    CHECK(Disjoint(l.trackHit, l.cover) && Disjoint(l.trackHit, l.artist));

    // The fraction follows the pointer along the track and stops at its ends.
    const float width = l.track.right - l.track.left;
    CHECK(bruma::ui::TrackFraction(l.track, l.track.left) == 0.0f);
    CHECK(bruma::ui::TrackFraction(l.track, l.track.left + width * 0.25f) > 0.249f);
    CHECK(bruma::ui::TrackFraction(l.track, l.track.left + width * 0.25f) < 0.251f);
    CHECK(bruma::ui::TrackFraction(l.track, l.track.left - 40.0f) == 0.0f);
    CHECK(bruma::ui::TrackFraction(l.track, l.track.right + 40.0f) == 1.0f);
    CHECK(bruma::ui::TrackFraction(D2D1::RectF(10.0f, 0.0f, 10.0f, 4.0f), 50.0f) == 0.0f);
}

void RunMediaPanelLayoutTests() {
    CheckTrackGrab();
    CheckOneSource();
    CheckSeveralSources();
    // Nonsense counts fall back to no footer.
    // The lyrics take a taller header; everything below moves down with it.
    const MediaPanelLayout plain = ComputeMediaPanelLayout(1);
    const MediaPanelLayout karaoke = ComputeMediaPanelLayout(1, true);
    CHECK(karaoke.heightDip > plain.heightDip);
    CHECK(karaoke.lyricsArea.bottom > plain.cover.bottom);
    CHECK(karaoke.track.top >= karaoke.lyricsArea.bottom);
    CHECK(Inside(karaoke.lyricsToggle, karaoke) && Inside(karaoke.playPause, karaoke));
    CHECK(ComputeMediaPanelLayout(0).chipCount == 0);
    CHECK(ComputeMediaPanelLayout(-3).chipCount == 0);
}

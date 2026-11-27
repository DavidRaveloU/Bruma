#pragma once
#include <d2d1.h>

namespace bruma::ui {

inline constexpr float kMediaPanelWidthDip = 380.0f;
// The most sources the footer lists; with more, the rest can only be the one that
// played last.
inline constexpr int kMaxMediaChips = 4;

// Where everything sits in the expanded island, in the panel's own DIPs.
struct MediaPanelLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F cover{};
    D2D1_RECT_F title{};
    D2D1_RECT_F artist{};
    // The spectrum bars at the right of the header, centred on the cover.
    D2D1_RECT_F spectrum{};

    // The progress bar: the track, and the two times under its ends.
    D2D1_RECT_F track{};
    // Where the pointer grabs the bar: the track is thin, so the area around it counts.
    D2D1_RECT_F trackHit{};
    D2D1_RECT_F elapsed{};
    D2D1_RECT_F total{};

    D2D1_RECT_F previous{};
    D2D1_RECT_F playPause{};
    D2D1_RECT_F next{};
    // Shuffle and repeat, either side of the three transport buttons.
    D2D1_RECT_F shuffle{};
    D2D1_RECT_F repeat{};

    // The lyrics button at the right end of the controls row, and the area the lyrics take
    // over (the cover, title and artist) when it is on.
    D2D1_RECT_F lyricsToggle{};
    // The save-to-library heart at the left end of the controls row (Spotify only).
    D2D1_RECT_F heart{};
    D2D1_RECT_F lyricsArea{};

    // The row that picks the source: one round button per app, from the left. Empty with
    // fewer than two: a single source needs no choosing.
    D2D1_RECT_F chip[kMaxMediaChips]{};
    int chipCount = 0;
};

// Pure geometry, no GPU. `sources` is how many apps have a media session; `lyrics` makes
// room for the karaoke where the header is. Everything
// lies inside the panel and the rows stack downward without overlapping.
MediaPanelLayout ComputeMediaPanelLayout(int sources, bool lyrics = false);

// How far along the track a pointer at `x` is, 0 to 1, clamped to the track's ends.
float TrackFraction(const D2D1_RECT_F& track, float x);

} // namespace bruma::ui

#pragma once
#include <d2d1.h>

namespace bruma::ui {

inline constexpr float kMediaPanelWidthDip = 320.0f;

// Where everything sits in the expanded island, in the panel's own DIPs.
struct MediaPanelLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F cover{};
    D2D1_RECT_F title{};
    D2D1_RECT_F artist{};

    // The progress bar: the track, and the two times under its ends.
    D2D1_RECT_F track{};
    D2D1_RECT_F elapsed{};
    D2D1_RECT_F total{};

    D2D1_RECT_F previous{};
    D2D1_RECT_F playPause{};
    D2D1_RECT_F next{};
};

// Pure geometry, no GPU. Everything lies inside the panel and the rows stack
// downward without overlapping.
MediaPanelLayout ComputeMediaPanelLayout();

} // namespace bruma::ui

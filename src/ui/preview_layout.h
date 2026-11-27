#pragma once
#include <d2d1.h>

#include <vector>

namespace bruma::ui {

inline constexpr float kPreviewPadDip = 14.0f;
inline constexpr float kPreviewGapDip = 12.0f;
inline constexpr float kPreviewThumbWDip = 220.0f;
inline constexpr float kPreviewThumbHDip = 140.0f;
inline constexpr float kPreviewMinCardWDip = 140.0f;
inline constexpr float kPreviewTitleHDip = 30.0f;
inline constexpr float kPreviewMediaHDip = 56.0f;
inline constexpr float kPreviewMediaMinWDip = 300.0f;
inline constexpr float kPreviewButtonDip = 36.0f;
inline constexpr float kPreviewCloseDip = 20.0f;
inline constexpr float kPreviewRadiusDip = 20.0f;

struct PreviewWindowSize {
    float width = 0.0f; // the window's own size, in any unit; only its shape counts
    float height = 0.0f;
};

struct PreviewCard {
    D2D1_RECT_F card;  // the whole card
    D2D1_RECT_F thumb; // where the live image goes, the window's shape fitted in
    D2D1_RECT_F title;
    D2D1_RECT_F close;
};

enum class PreviewHit { None, Card, Close, Previous, PlayPause, Next };

struct PreviewTarget {
    PreviewHit kind = PreviewHit::None;
    int index = -1; // the card, for Card and Close
};

// What the hover card of an app shows: a card per open window, and below them a strip with the
// app's media controls when it has a media session. Pure geometry in DIPs, no window or GPU.
struct PreviewLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;
    std::vector<PreviewCard> cards;
    bool hasMedia = false;
    D2D1_RECT_F media{};
    D2D1_RECT_F mediaText{};
    D2D1_RECT_F previous{};
    D2D1_RECT_F playPause{};
    D2D1_RECT_F next{};

    // What is at the point. The buttons and the close marks win over the card they sit on.
    PreviewTarget HitTest(float x, float y) const;
};

// Cards go left to right and wrap to a new row when `availableWidthDip` is full; each row is
// centred. Each thumbnail keeps its window's shape inside kPreviewThumbWDip x kPreviewThumbHDip
// and is never blown up past 1.5x. No windows and no media gives an empty layout.
PreviewLayout ComputePreviewLayout(const std::vector<PreviewWindowSize>& windows, bool media, float availableWidthDip);

} // namespace bruma::ui

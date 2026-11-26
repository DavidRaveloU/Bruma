#include "ui/media_panel_layout.h"

namespace bruma::ui {

namespace {
constexpr float kInset = 16.0f;
constexpr float kCoverSize = 80.0f;
constexpr float kCoverGap = 14.0f;
constexpr float kTitleHeight = 24.0f;
constexpr float kArtistHeight = 20.0f;
constexpr float kTrackGap = 18.0f;
constexpr float kTrackHeight = 4.0f;
constexpr float kTimeHeight = 16.0f;
constexpr float kTimeWidth = 48.0f;
constexpr float kControlsGap = 10.0f;
constexpr float kSideButton = 36.0f;
constexpr float kMainButton = 44.0f;
constexpr float kButtonGap = 18.0f;
} // namespace

MediaPanelLayout ComputeMediaPanelLayout() {
    MediaPanelLayout layout;
    layout.widthDip = kMediaPanelWidthDip;

    layout.cover = D2D1::RectF(kInset, kInset, kInset + kCoverSize, kInset + kCoverSize);

    // The two text lines sit together, centred on the cover's height.
    const float textLeft = layout.cover.right + kCoverGap;
    const float textTop = layout.cover.top + (kCoverSize - kTitleHeight - kArtistHeight) * 0.5f;
    layout.title = D2D1::RectF(textLeft, textTop, layout.widthDip - kInset, textTop + kTitleHeight);
    layout.artist = D2D1::RectF(textLeft, layout.title.bottom, layout.widthDip - kInset,
                                layout.title.bottom + kArtistHeight);

    const float trackTop = layout.cover.bottom + kTrackGap;
    layout.track = D2D1::RectF(kInset, trackTop, layout.widthDip - kInset, trackTop + kTrackHeight);
    const float timeTop = layout.track.bottom + 6.0f;
    layout.elapsed = D2D1::RectF(kInset, timeTop, kInset + kTimeWidth, timeTop + kTimeHeight);
    layout.total = D2D1::RectF(layout.widthDip - kInset - kTimeWidth, timeTop,
                               layout.widthDip - kInset, timeTop + kTimeHeight);

    // Previous, play/pause and next, centred as a group and aligned on one line.
    const float rowTop = layout.elapsed.bottom + kControlsGap;
    const float rowMid = rowTop + kMainButton * 0.5f;
    const float groupWidth = kSideButton * 2.0f + kMainButton + kButtonGap * 2.0f;
    float x = (layout.widthDip - groupWidth) * 0.5f;
    layout.previous = D2D1::RectF(x, rowMid - kSideButton * 0.5f, x + kSideButton,
                                  rowMid + kSideButton * 0.5f);
    x += kSideButton + kButtonGap;
    layout.playPause = D2D1::RectF(x, rowTop, x + kMainButton, rowTop + kMainButton);
    x += kMainButton + kButtonGap;
    layout.next = D2D1::RectF(x, rowMid - kSideButton * 0.5f, x + kSideButton,
                              rowMid + kSideButton * 0.5f);

    layout.heightDip = layout.playPause.bottom + kInset;
    return layout;
}

} // namespace bruma::ui

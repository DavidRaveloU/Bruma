#include "ui/media_panel_layout.h"

#include <algorithm>

namespace bruma::ui {

namespace {
constexpr float kInset = 20.0f;
constexpr float kCoverSize = 132.0f;
constexpr float kCoverGap = 14.0f;
constexpr float kTitleHeight = 26.0f;
constexpr float kArtistHeight = 20.0f;
constexpr float kTrackGap = 16.0f;
constexpr float kTrackHeight = 4.0f;
constexpr float kTrackGrabY = 8.0f;
constexpr float kTrackGrabX = 6.0f;
constexpr float kTimeHeight = 16.0f;
constexpr float kTimeWidth = 48.0f;
constexpr float kControlsGap = 8.0f;
constexpr float kSideButton = 36.0f;
constexpr float kToggleButton = 32.0f;
constexpr float kMainButton = 48.0f;
constexpr float kButtonGap = 20.0f;
constexpr float kChipsGap = 14.0f;
constexpr float kChipHeight = 28.0f;
constexpr float kChipSpacing = 8.0f;
constexpr float kBottomInset = 16.0f;
} // namespace

MediaPanelLayout ComputeMediaPanelLayout(int sources) {
    MediaPanelLayout layout;
    layout.widthDip = kMediaPanelWidthDip;

    // The cover is the face of the panel: large, centred, with the text under it.
    const float coverLeft = (layout.widthDip - kCoverSize) * 0.5f;
    layout.cover = D2D1::RectF(coverLeft, kInset, coverLeft + kCoverSize, kInset + kCoverSize);

    layout.title = D2D1::RectF(kInset, layout.cover.bottom + kCoverGap, layout.widthDip - kInset,
                               layout.cover.bottom + kCoverGap + kTitleHeight);
    layout.artist = D2D1::RectF(kInset, layout.title.bottom, layout.widthDip - kInset,
                                layout.title.bottom + kArtistHeight);

    const float trackTop = layout.artist.bottom + kTrackGap;
    layout.track = D2D1::RectF(kInset, trackTop, layout.widthDip - kInset, trackTop + kTrackHeight);
    layout.trackHit = D2D1::RectF(layout.track.left - kTrackGrabX, layout.track.top - kTrackGrabY,
                                  layout.track.right + kTrackGrabX, layout.track.bottom + kTrackGrabY);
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

    layout.lyricsToggle = D2D1::RectF(layout.widthDip - kInset - kToggleButton, rowMid - kToggleButton * 0.5f,
                                      layout.widthDip - kInset, rowMid + kToggleButton * 0.5f);
    layout.lyricsArea = D2D1::RectF(kInset * 0.5f, kInset, layout.widthDip - kInset * 0.5f,
                                    layout.artist.bottom);

    float bottom = layout.playPause.bottom;
    if (sources >= 2) {
        layout.chipCount = std::min(sources, kMaxMediaChips);
        const float top = bottom + kChipsGap;
        const float room = layout.widthDip - kInset * 2.0f;
        const float width = (room - kChipSpacing * static_cast<float>(layout.chipCount - 1)) /
                            static_cast<float>(layout.chipCount);
        for (int i = 0; i < layout.chipCount; ++i) {
            const float left = kInset + (width + kChipSpacing) * static_cast<float>(i);
            layout.chip[i] = D2D1::RectF(left, top, left + width, top + kChipHeight);
        }
        bottom = top + kChipHeight;
    }

    layout.heightDip = bottom + kBottomInset;
    return layout;
}

float TrackFraction(const D2D1_RECT_F& track, float x) {
    const float width = track.right - track.left;
    if (width <= 0.0f) return 0.0f;
    return std::clamp((x - track.left) / width, 0.0f, 1.0f);
}

} // namespace bruma::ui

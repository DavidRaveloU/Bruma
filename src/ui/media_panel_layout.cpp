#include "ui/media_panel_layout.h"

#include <algorithm>

namespace bruma::ui {

namespace {
constexpr float kInset = 24.0f;
constexpr float kCoverSize = 64.0f;
constexpr float kCoverGap = 16.0f;
constexpr float kTitleHeight = 24.0f;
constexpr float kArtistHeight = 20.0f;
// With the lyrics on, the header grows to hold five lines.
constexpr float kLyricsBlock = 150.0f;
constexpr float kProgressGap = 14.0f;
constexpr float kProgressRow = 16.0f;
constexpr float kTrackHeight = 4.0f;
constexpr float kTrackGrabY = 8.0f;
constexpr float kTrackGrabX = 6.0f;
constexpr float kTimeWidth = 36.0f;
constexpr float kTimeGap = 8.0f;
constexpr float kControlsGap = 8.0f;
constexpr float kSideButton = 34.0f;
constexpr float kToggleButton = 28.0f;
constexpr float kModeButton = 30.0f;
constexpr float kModeGap = 12.0f;
constexpr float kMainButton = 46.0f;
constexpr float kButtonGap = 22.0f;
constexpr float kChipsGap = 10.0f;
constexpr float kChipSize = 32.0f;
constexpr float kSpectrumWidth = 36.0f;
constexpr float kSpectrumHeight = 22.0f;
constexpr float kSpectrumGap = 14.0f;
constexpr float kChipSpacing = 8.0f;
constexpr float kBottomInset = 18.0f;
} // namespace

MediaPanelLayout ComputeMediaPanelLayout(int sources, bool lyrics) {
    MediaPanelLayout layout;
    layout.widthDip = kMediaPanelWidthDip;

    // The header: a small cover with the title and artist beside it, centred on it.
    layout.cover = D2D1::RectF(kInset, kInset, kInset + kCoverSize, kInset + kCoverSize);
    const float textLeft = layout.cover.right + kCoverGap;
    const float textTop = kInset + (kCoverSize - kTitleHeight - kArtistHeight) * 0.5f;
    const float coverMid = kInset + kCoverSize * 0.5f;
    layout.spectrum = D2D1::RectF(layout.widthDip - kInset - kSpectrumWidth, coverMid - kSpectrumHeight * 0.5f,
                                  layout.widthDip - kInset, coverMid + kSpectrumHeight * 0.5f);
    const float textRight = layout.spectrum.left - kSpectrumGap;
    layout.title = D2D1::RectF(textLeft, textTop, textRight, textTop + kTitleHeight);
    layout.artist = D2D1::RectF(textLeft, layout.title.bottom, textRight, layout.title.bottom + kArtistHeight);
    float headerBottom = layout.cover.bottom;
    if (lyrics) headerBottom = kInset + kLyricsBlock;
    layout.lyricsArea = D2D1::RectF(kInset * 0.5f, kInset, layout.widthDip - kInset * 0.5f, headerBottom);

    // One line for the progress: time played, the track, time left.
    const float rowTop = headerBottom + kProgressGap;
    const float rowMid = rowTop + kProgressRow * 0.5f;
    layout.elapsed = D2D1::RectF(kInset, rowTop, kInset + kTimeWidth, rowTop + kProgressRow);
    layout.total = D2D1::RectF(layout.widthDip - kInset - kTimeWidth, rowTop, layout.widthDip - kInset,
                               rowTop + kProgressRow);
    layout.track = D2D1::RectF(layout.elapsed.right + kTimeGap, rowMid - kTrackHeight * 0.5f,
                               layout.total.left - kTimeGap, rowMid + kTrackHeight * 0.5f);
    layout.trackHit = D2D1::RectF(layout.track.left - kTrackGrabX, layout.track.top - kTrackGrabY,
                                  layout.track.right + kTrackGrabX, layout.track.bottom + kTrackGrabY);

    // Previous, play/pause and next, centred as a group and aligned on one line.
    const float controlsTop = layout.elapsed.bottom + kControlsGap;
    const float controlsMid = controlsTop + kMainButton * 0.5f;
    // Shuffle and repeat are part of the group, so it stays centred whichever are shown.
    const float groupWidth = kModeButton * 2.0f + kModeGap * 2.0f + kSideButton * 2.0f + kMainButton +
                             kButtonGap * 2.0f;
    float x = (layout.widthDip - groupWidth) * 0.5f;
    layout.shuffle = D2D1::RectF(x, controlsMid - kModeButton * 0.5f, x + kModeButton,
                                 controlsMid + kModeButton * 0.5f);
    x += kModeButton + kModeGap;
    layout.previous = D2D1::RectF(x, controlsMid - kSideButton * 0.5f, x + kSideButton,
                                  controlsMid + kSideButton * 0.5f);
    x += kSideButton + kButtonGap;
    layout.playPause = D2D1::RectF(x, controlsTop, x + kMainButton, controlsTop + kMainButton);
    x += kMainButton + kButtonGap;
    layout.next = D2D1::RectF(x, controlsMid - kSideButton * 0.5f, x + kSideButton,
                              controlsMid + kSideButton * 0.5f);
    x += kSideButton + kModeGap;
    layout.repeat = D2D1::RectF(x, controlsMid - kModeButton * 0.5f, x + kModeButton,
                                controlsMid + kModeButton * 0.5f);

    layout.lyricsToggle = D2D1::RectF(layout.widthDip - kInset - kToggleButton,
                                      controlsMid - kToggleButton * 0.5f, layout.widthDip - kInset,
                                      controlsMid + kToggleButton * 0.5f);

    layout.heart = D2D1::RectF(kInset, controlsMid - kToggleButton * 0.5f, kInset + kToggleButton,
                               controlsMid + kToggleButton * 0.5f);

    float bottom = layout.playPause.bottom;
    if (sources >= 2) {
        layout.chipCount = std::min(sources, kMaxMediaChips);
        const float top = bottom + kChipsGap;
        for (int i = 0; i < layout.chipCount; ++i) {
            const float left = kInset + (kChipSize + kChipSpacing) * static_cast<float>(i);
            layout.chip[i] = D2D1::RectF(left, top, left + kChipSize, top + kChipSize);
        }
        bottom = top + kChipSize;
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

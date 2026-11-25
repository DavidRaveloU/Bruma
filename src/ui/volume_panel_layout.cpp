#include "ui/volume_panel_layout.h"

#include "ui/theme.h"

namespace bruma::ui {

namespace {

constexpr float kMuteDip = 26.0f;
constexpr float kMuteGap = 4.0f;
constexpr float kTrackHeightDip = 6.0f;
constexpr float kTrackHitHeightDip = 24.0f;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

} // namespace

int VolumePanelLayout::RowAt(float xDip, float yDip) const {
    for (size_t i = 0; i < rows.size(); ++i) {
        if (Inside(rows[i], xDip, yDip)) return static_cast<int>(i);
    }
    return -1;
}

VolumePanelLayout ComputeVolumePanelLayout(int outputCount) {
    VolumePanelLayout layout;
    const bool list = outputCount >= 1;
    layout.widthDip = list ? kVolumeListWidthDip : kVolumePanelWidthDip;

    const float midY = kVolumeSliderHeightDip * 0.5f;
    const float inset = theme::PadX;
    layout.mute = D2D1::RectF(inset, midY - kMuteDip * 0.5f, inset + kMuteDip,
                              midY + kMuteDip * 0.5f);
    layout.track = D2D1::RectF(inset + kMuteDip + kMuteGap, midY - kTrackHeightDip * 0.5f,
                               layout.widthDip - inset, midY + kTrackHeightDip * 0.5f);
    layout.trackHit = D2D1::RectF(layout.track.left, midY - kTrackHitHeightDip * 0.5f,
                                  layout.track.right, midY + kTrackHitHeightDip * 0.5f);

    layout.heightDip = kVolumeSliderHeightDip;
    if (list) {
        float top = kVolumeSliderHeightDip;
        for (int i = 0; i < outputCount; ++i) {
            layout.rows.push_back(D2D1::RectF(kVolumeListInsetDip, top,
                                              layout.widthDip - kVolumeListInsetDip,
                                              top + kVolumeRowHeightDip));
            top += kVolumeRowHeightDip;
        }
        layout.heightDip = top + kVolumeListInsetDip;
    }
    return layout;
}

} // namespace bruma::ui

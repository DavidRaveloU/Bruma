#pragma once
#include <d2d1.h>

#include <vector>

namespace bruma::ui {

inline constexpr float kVolumePanelWidthDip = 180.0f;
inline constexpr float kVolumeListWidthDip = 260.0f;
inline constexpr float kVolumeSliderHeightDip = 44.0f;
inline constexpr float kVolumeRowHeightDip = 32.0f;
inline constexpr float kVolumeListInsetDip = 6.0f;

// Everything the volume panel paints, in DIPs. Pure math, no window or device.
// The slider row is always there; the output list under it whenever there is at
// least one output, so the panel always says where sound goes.
struct VolumePanelLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F mute{};
    D2D1_RECT_F track{};
    D2D1_RECT_F trackHit{}; // taller than the track so it can be grabbed

    // One rect per output, in the order they were given. Empty with no list.
    std::vector<D2D1_RECT_F> rows;

    // Index of the output row under the point, or -1.
    int RowAt(float xDip, float yDip) const;
};

VolumePanelLayout ComputeVolumePanelLayout(int outputCount);

} // namespace bruma::ui

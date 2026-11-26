#pragma once
#include <d2d1.h>

#include <vector>

namespace bruma::ui {

inline constexpr float kBatteryPanelWidthDip = 240.0f;
inline constexpr float kBatteryInsetDip = 6.0f;
inline constexpr float kBatteryHeaderHeightDip = 58.0f;
inline constexpr float kBatteryRowHeightDip = 32.0f;
inline constexpr float kBatteryListGapDip = 4.0f;
inline constexpr float kBatteryIconWidthDip = 30.0f;
inline constexpr float kBatteryIconHeightDip = 15.0f;

// Everything the battery panel paints, in DIPs. Pure math, no window or device.
// The header (picture, percentage, what the battery is doing) is always there; the
// plan list under it whenever Windows has any plan to offer.
struct BatteryPanelLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F icon{};   // where the battery is drawn
    D2D1_RECT_F title{};  // the percentage, beside it
    D2D1_RECT_F status{}; // one line under both

    // One rect per plan, in the order given. Empty with no list.
    std::vector<D2D1_RECT_F> rows;

    // Index of the plan row under the point, or -1.
    int RowAt(float xDip, float yDip) const;
};

BatteryPanelLayout ComputeBatteryPanelLayout(int planCount);

} // namespace bruma::ui

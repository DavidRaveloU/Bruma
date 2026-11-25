#pragma once
#include <d2d1.h>

#include <vector>

namespace bruma::ui {

inline constexpr float kPowerPanelWidthDip = 200.0f;
inline constexpr float kPowerRowHeightDip = 32.0f;
inline constexpr float kPowerInsetDip = 6.0f;
inline constexpr float kPowerButtonHeightDip = 30.0f;
inline constexpr float kPowerTitleHeightDip = 40.0f;

// Everything the power panel paints, in DIPs. Pure math, no window or device. Two
// views of the same panel: the list of actions, and the question that follows an
// action that needs confirming.
struct PowerPanelLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    // The list view: one row per action, in the order given.
    std::vector<D2D1_RECT_F> rows;

    // The confirmation view.
    D2D1_RECT_F title{};
    D2D1_RECT_F cancel{};
    D2D1_RECT_F confirm{};

    // Index of the action row under the point, or -1.
    int RowAt(float xDip, float yDip) const;
};

PowerPanelLayout ComputePowerPanelLayout(int actionCount, bool confirming);

} // namespace bruma::ui

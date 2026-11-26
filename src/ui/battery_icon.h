#pragma once
#include <d2d1.h>
#include <d2d1_1.h>

#include "core/battery.h"

namespace bruma::ui {

// Where each part of the battery picture goes inside a slot. Pure math.
struct BatteryParts {
    D2D1_RECT_F body{};  // the outline
    D2D1_RECT_F nub{};   // the terminal on the right
    D2D1_RECT_F fill{};  // the charge, inside the body; empty at 0%
    D2D1_RECT_F bolt{};  // where the charging bolt (or the lone bolt) is drawn
};

BatteryParts ComputeBatteryParts(const D2D1_RECT_F& slot, int percent);

// Draws the battery in `slot`: outline, charge level, and a bolt while charging.
// Without a battery (a desktop) it draws the bolt alone. `outline` and `fill` carry
// the colour (the fill turns to `warn` when the battery is low and not charging);
// `halo` is the bar's background, drawn around the bolt so it reads over the charge.
void DrawBatteryIcon(ID2D1DeviceContext* context, const D2D1_RECT_F& slot,
                     const core::BatteryState& state, ID2D1Brush* outline, ID2D1Brush* fill,
                     ID2D1Brush* warn, ID2D1Brush* halo);

} // namespace bruma::ui

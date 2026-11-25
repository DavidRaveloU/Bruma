#pragma once
#include <d2d1.h>

#include <vector>

#include "core/control_center_model.h"
#include "ui/notification_list_layout.h"

namespace bruma::ui {

inline constexpr float kControlPaddingDip = 16.0f;
inline constexpr float kControlGapDip = 12.0f;
inline constexpr float kControlCellWidthDip = 72.0f;
inline constexpr float kControlRowHeightDip = 64.0f;

// Everything the Control Center paints, in DIPs. Pure math: no window, no device,
// no state. Modules fill a kControlColumns-wide grid in order, each at the first
// free spot that fits it.
struct ControlCenterLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    // One rect per module, in the order they were given.
    std::vector<D2D1_RECT_F> modules;

    // The notification history under the modules. A fixed-height viewport, so it
    // never changes the panel's size.
    NotificationListLayout notifications;

    // Index of the module under the point, or -1 for the padding, a gap or outside.
    int ModuleAt(float xDip, float yDip) const;
};

ControlCenterLayout ComputeControlCenterLayout(const core::ControlModule* modules, int count);

} // namespace bruma::ui

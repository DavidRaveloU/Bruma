#pragma once
#include <d2d1.h>

namespace bruma::ui {

inline constexpr float kNotificationHeaderDip = 28.0f;
inline constexpr float kNotificationRowDip = 58.0f;
inline constexpr float kNotificationGapDip = 6.0f;
inline constexpr int kNotificationVisibleRows = 4;
inline constexpr float kNotificationCloseDip = 22.0f;

// The "Notifications" header and the scrolling list below it, in DIPs. Pure math:
// no window, no device, no state. The list is a fixed-height viewport, so the
// Control Center never changes size whatever the number of notifications.
struct NotificationListLayout {
    D2D1_RECT_F bounds{};
    D2D1_RECT_F header{};
    D2D1_RECT_F clearAll{};
    D2D1_RECT_F list{};

    // `scrollDip` is applied here so no caller ever adds the offset twice.
    D2D1_RECT_F Row(int index, float scrollDip) const;

    // The dismiss button inside a row.
    D2D1_RECT_F Close(int index, float scrollDip) const;

    // Clamps to the real scroll range for `count` rows.
    float ClampScroll(float scrollDip, int count) const;

    // -1 for the header, the gaps, the padding, or a row scrolled out of view.
    int RowAt(float xDip, float yDip, float scrollDip, int count) const;

    // The row whose dismiss button is under the point, or -1.
    int CloseAt(float xDip, float yDip, float scrollDip, int count) const;
};

NotificationListLayout ComputeNotificationListLayout(float leftDip, float topDip, float widthDip);

} // namespace bruma::ui

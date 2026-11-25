#include "ui/notification_list_layout.h"

#include <algorithm>

namespace bruma::ui {

namespace {

constexpr float kClearWidthDip = 64.0f;
constexpr float kRowPitchDip = kNotificationRowDip + kNotificationGapDip;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

} // namespace

NotificationListLayout ComputeNotificationListLayout(float leftDip, float topDip,
                                                     float widthDip) {
    NotificationListLayout layout;
    const float right = leftDip + widthDip;
    const float listTop = topDip + kNotificationHeaderDip;
    const float listHeight =
        static_cast<float>(kNotificationVisibleRows) * kRowPitchDip - kNotificationGapDip;

    layout.header = D2D1::RectF(leftDip, topDip, right, listTop);
    layout.clearAll = D2D1::RectF(right - kClearWidthDip, topDip, right, listTop);
    layout.list = D2D1::RectF(leftDip, listTop, right, listTop + listHeight);
    layout.bounds = D2D1::RectF(leftDip, topDip, right, listTop + listHeight);
    return layout;
}

D2D1_RECT_F NotificationListLayout::Row(int index, float scrollDip) const {
    const float top = list.top + static_cast<float>(index) * kRowPitchDip - scrollDip;
    return D2D1::RectF(list.left, top, list.right, top + kNotificationRowDip);
}

D2D1_RECT_F NotificationListLayout::Close(int index, float scrollDip) const {
    const D2D1_RECT_F row = Row(index, scrollDip);
    const float midY = (row.top + row.bottom) * 0.5f;
    const float right = row.right - 8.0f;
    return D2D1::RectF(right - kNotificationCloseDip, midY - kNotificationCloseDip * 0.5f, right,
                       midY + kNotificationCloseDip * 0.5f);
}

float NotificationListLayout::ClampScroll(float scrollDip, int count) const {
    const float content =
        count > 0 ? static_cast<float>(count) * kRowPitchDip - kNotificationGapDip : 0.0f;
    const float maxScroll = std::max(0.0f, content - (list.bottom - list.top));
    return std::clamp(scrollDip, 0.0f, maxScroll);
}

int NotificationListLayout::RowAt(float xDip, float yDip, float scrollDip, int count) const {
    if (!Inside(list, xDip, yDip)) return -1;
    for (int i = 0; i < count; ++i) {
        if (Inside(Row(i, scrollDip), xDip, yDip)) return i;
    }
    return -1;
}

int NotificationListLayout::CloseAt(float xDip, float yDip, float scrollDip, int count) const {
    const int row = RowAt(xDip, yDip, scrollDip, count);
    if (row < 0) return -1;
    return Inside(Close(row, scrollDip), xDip, yDip) ? row : -1;
}

} // namespace bruma::ui

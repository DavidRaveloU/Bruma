#include "ui/bluetooth_panel_layout.h"

#include <algorithm>

namespace bruma::ui {

namespace {

// Geometry in DIPs, on the panel rhythm the other flyouts already use. Rows are
// two lines tall (name over state), so they are taller than the Wi-Fi ones.
constexpr float kHeaderDip = 40.0f;
constexpr float kRowDip = 44.0f;
constexpr float kFooterDip = 44.0f;
constexpr float kPadding = 10.0f;
constexpr float kRowInset = 12.0f;
constexpr float kScanTitleDip = 24.0f;
constexpr float kMessageDip = 16.0f;
constexpr float kGapDip = 8.0f;
constexpr int kVisibleRows = 4;

// Switch: 36x20 track with a 26 DIP target. The track is the visual, the target
// is what the pointer has to hit.
constexpr float kSwitchWidth = 36.0f;
constexpr float kSwitchHeight = 20.0f;
constexpr float kSwitchHitHeight = 26.0f;
constexpr float kSwitchGap = 10.0f;

// Footer button: 32 tall inside the 44 DIP footer, inset like a row's content.
constexpr float kButtonHeight = 32.0f;
constexpr float kButtonInsetY = (kFooterDip - kButtonHeight) * 0.5f;

// Scrollbar: 3 DIP thumb inside a wider grab band, never shorter than 16.
constexpr float kScrollWidth = 3.0f;
constexpr float kScrollGrabWidth = 11.0f;
constexpr float kScrollMinThumb = 16.0f;

} // namespace

D2D1_RECT_F BluetoothPanelLayout::Row(int index, float scrollDip) const {
    const float top = list.top + static_cast<float>(index) * kRowDip - scrollDip;
    return D2D1::RectF(list.left, top, list.right, top + kRowDip);
}

D2D1_RECT_F BluetoothPanelLayout::ScrollTrack() const {
    return D2D1::RectF(list.right - kScrollWidth, list.top, list.right, list.bottom);
}

D2D1_RECT_F BluetoothPanelLayout::ScrollHit() const {
    const D2D1_RECT_F track = ScrollTrack();
    const float midX = (track.left + track.right) * 0.5f;
    const float half = kScrollGrabWidth * 0.5f;
    return D2D1::RectF(midX - half, track.top, midX + half, track.bottom);
}

D2D1_RECT_F BluetoothPanelLayout::ScrollThumb(float scrollDip) const {
    const D2D1_RECT_F track = ScrollTrack();
    const float trackHeight = track.bottom - track.top;
    if (scrollMaxDip <= 0.0f || trackHeight <= 0.0f) return D2D1::RectF();

    // Proportional to what is visible, but the minimum keeps a long list from
    // producing a thumb too thin to grab.
    const float content = trackHeight + scrollMaxDip;
    const float thumbHeight = std::min(
        trackHeight, std::max(kScrollMinThumb, trackHeight * trackHeight / content));
    const float travel = trackHeight - thumbHeight;
    const float offset = std::clamp(scrollDip, 0.0f, scrollMaxDip);
    const float top = track.top + (travel > 0.0f ? offset / scrollMaxDip * travel : 0.0f);
    return D2D1::RectF(track.left, top, track.right, top + thumbHeight);
}

float BluetoothPanelLayout::ClampScroll(float scrollDip, int rowCount) const {
    const float viewport = list.bottom - list.top;
    const float content = static_cast<float>(rowCount) * kRowDip;
    return std::clamp(scrollDip, 0.0f, std::max(0.0f, content - viewport));
}

int BluetoothPanelLayout::RowAt(float xDip, float yDip, float scrollDip, int rowCount) const {
    // The viewport is the authority: a row above its top or below its bottom is
    // not under the pointer, even while its index still exists.
    if (yDip < list.top || yDip >= list.bottom) return -1;
    if (xDip < list.left || xDip > list.right) return -1;

    const float contentY = yDip - list.top + scrollDip;
    const int index = static_cast<int>(contentY / kRowDip);
    if (index < 0 || index >= rowCount) return -1;
    return index;
}

BluetoothPanelLayout ComputeBluetoothPanelLayout(const BluetoothPanelInput& input) {
    BluetoothPanelLayout layout;

    const float width = input.widthDip;
    const float listHeight = static_cast<float>(kVisibleRows) * kRowDip;
    const float messageBlock = input.message ? kGapDip + kMessageDip : 0.0f;
    const float listTop =
        kHeaderDip + (input.scanOpen ? kScanTitleDip : 0.0f) + messageBlock;

    layout.visibleRows = kVisibleRows;
    layout.rowDip = kRowDip;
    layout.scrollMaxDip =
        std::max(0.0f, static_cast<float>(input.rowCount) * kRowDip - listHeight);

    layout.header = D2D1::RectF(0.0f, 0.0f, width, kHeaderDip);

    // The switch is anchored to the trailing edge, so the title must stop before
    // it; the gap keeps a long device count off the track.
    const float switchRight = width - kPadding - kRowInset;
    layout.switchTrack = D2D1::RectF(switchRight - kSwitchWidth,
                                     (kHeaderDip - kSwitchHeight) * 0.5f, switchRight,
                                     (kHeaderDip + kSwitchHeight) * 0.5f);
    const float hitHalf = kSwitchHitHeight * 0.5f;
    layout.switchHit =
        D2D1::RectF(layout.switchTrack.left, kHeaderDip * 0.5f - hitHalf,
                    layout.switchTrack.right, kHeaderDip * 0.5f + hitHalf);

    layout.title = D2D1::RectF(kPadding + kRowInset, 0.0f,
                               layout.switchTrack.left - kSwitchGap, kHeaderDip);

    if (input.scanOpen) {
        layout.scanTitle = D2D1::RectF(kPadding + kRowInset, kHeaderDip,
                                       width - kPadding - kRowInset,
                                       kHeaderDip + kScanTitleDip);
    }

    if (input.message) {
        const float top =
            (input.scanOpen ? layout.scanTitle.bottom : kHeaderDip) + kGapDip;
        layout.message = D2D1::RectF(kPadding + kRowInset, top,
                                     width - kPadding - kRowInset, top + kMessageDip);
    }

    layout.list = D2D1::RectF(kPadding, listTop, width - kPadding, listTop + listHeight);
    layout.footer = D2D1::RectF(0.0f, layout.list.bottom, width, layout.list.bottom + kFooterDip);
    layout.button = D2D1::RectF(kPadding + kRowInset, layout.footer.top + kButtonInsetY,
                                width - kPadding - kRowInset, layout.footer.bottom - kButtonInsetY);

    layout.heightDip = layout.footer.bottom;
    layout.panel = D2D1::RectF(0.0f, 0.0f, width, layout.heightDip);
    return layout;
}

} // namespace bruma::ui

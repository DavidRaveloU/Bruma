#pragma once
#include <d2d1.h>

namespace bruma::ui {

// Everything the Bluetooth panel paints, in DIPs. Pure math: no window, no
// device, no state. The header carries the adapter switch, the list scrolls
// inside a fixed viewport, and the footer holds the one button the body offers
// (Pair in the paired list, Cancel in the scan view).
struct BluetoothPanelLayout {
    float heightDip = 0.0f;
    int visibleRows = 0;
    float rowDip = 0.0f;
    float scrollMaxDip = 0.0f;

    D2D1_RECT_F panel{};
    D2D1_RECT_F header{};
    D2D1_RECT_F title{};
    D2D1_RECT_F switchTrack{};
    D2D1_RECT_F switchHit{};

    // Scan view only: the body's title line (empty rect in the paired list).
    D2D1_RECT_F scanTitle{};

    // The reason line: a failed pairing in the scan view, or a failed unpair in
    // the paired list. Reserved only while it is shown, so it never covers a row.
    D2D1_RECT_F message{};

    // The scrolling viewport. Rows are placed from its top minus the scroll.
    D2D1_RECT_F list{};

    D2D1_RECT_F footer{};
    D2D1_RECT_F button{};

    // `scrollDip` is applied here so no caller ever adds the offset twice.
    D2D1_RECT_F Row(int index, float scrollDip) const;

    D2D1_RECT_F ScrollTrack() const;
    D2D1_RECT_F ScrollHit() const;

    // Proportional, never shorter than the grab minimum. Empty when the rows fit.
    D2D1_RECT_F ScrollThumb(float scrollDip) const;

    // Clamps to the real scroll range for `rowCount` rows.
    float ClampScroll(float scrollDip, int rowCount) const;

    // -1 for the header, the footer, the padding, or a row scrolled out of view.
    int RowAt(float xDip, float yDip, float scrollDip, int rowCount) const;
};

struct BluetoothPanelInput {
    float widthDip = 300.0f;
    int rowCount = 0;
    bool scanOpen = false;
    bool message = false;
};

BluetoothPanelLayout ComputeBluetoothPanelLayout(const BluetoothPanelInput& input);

} // namespace bruma::ui

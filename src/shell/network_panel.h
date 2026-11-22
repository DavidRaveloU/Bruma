#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "core/wifi_connection.h"
#include "gfx/surface.h"
#include "platform/network.h"
#include "platform/radio.h"

namespace bruma::shell {

// Floating Wi-Fi list, shown while the pointer rests on the bar's network slot.
// Same shape as VolumePopover: a topmost no-activate window with its own
// per-pixel-alpha surface, every rect inside in DIPs, only the window placement
// in pixels. The header carries a radio switch.
// Rows with a saved profile connect on click; the connected row disconnects.
// Rows without a profile are still inert: creating one is a later unit.
// A status strip sits under the header while a connection is in progress or
// failed, so the row area loses one row for as long as it is shown.
// Every network is listed and the list scrolls inside that area, by wheel or by
// dragging the slim scrollbar.
class NetworkPanel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Network& network,
                platform::Radio& radio);

    // `dpi` and both rects are screen pixels: the network slot's pointer target
    // and the bar window. The panel is centred on the slot, just below the bar.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx);
    void Hide();
    bool Visible() const { return visible_; }

    // Re-reads the radio and the list after the radio changed outside the
    // panel, so the header and the rows never disagree with Windows.
    void Refresh();

    // Driven by the bar's existing 250 ms timer: repaints on a connection state
    // change and hides the panel once the pointer left the icon, the panel and
    // the gap between them.
    void Tick();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void LoadNetworks();
    void Reload();
    bool PointInside(const POINT& point) const;
    bool RadioOff() const;
    float Dpi() const;

    // Follows the platform's connection phase: repaints, and resizes when the
    // status strip appears or disappears so it never overlaps a row.
    void SyncStatus();

    // Layout in DIPs, derived from the cached network count and phase. Row
    // rects already carry the scroll offset, so callers never add it again.
    float WidthDip() const;
    float HeightDip() const;
    float StripHeightDip() const;
    int VisibleRows() const;
    float VisibleHeightDip() const;
    float MaxScrollDip() const;
    D2D1_RECT_F ListRectDip(float widthDip) const;
    D2D1_RECT_F RowRectDip(int index, float widthDip) const;
    D2D1_RECT_F SwitchRectDip(float widthDip) const;
    D2D1_RECT_F SwitchHitRectDip(float widthDip) const;
    D2D1_RECT_F ScrollTrackRectDip(float widthDip) const;
    D2D1_RECT_F ScrollHitRectDip(float widthDip) const;
    D2D1_RECT_F ThumbRectDip(float widthDip, float trackHeightDip) const;

    void ScrollTo(float offsetDip);
    void ScrollThumbTo(float yDip);
    int RowAt(float xDip, float yDip) const;

    gfx::Device* device_ = nullptr;
    platform::Network* network_ = nullptr;
    platform::Radio* radio_ = nullptr;
    gfx::Surface surface_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> count_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> message_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> statusText_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> row_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis_;

    RECT iconPx_{};
    RECT barPx_{};
    std::vector<core::WifiNetwork> networks_;
    core::ConnectionStatus status_{};
    wchar_t countText_[32] = L"";
    int hoverRow_ = -1;
    float scrollDip_ = 0.0f;
    float dragOffsetDip_ = 0.0f;
    bool draggingThumb_ = false;
    bool trackingMouse_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell

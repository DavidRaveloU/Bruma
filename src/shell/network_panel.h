#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "gfx/surface.h"
#include "platform/network.h"

namespace bruma::shell {

// Floating Wi-Fi list, shown while the pointer rests on the bar's network slot.
// Same shape as VolumePopover: a topmost no-activate window with its own
// per-pixel-alpha surface, every rect inside in DIPs, only the window placement
// in pixels. This round it only lists; it cannot connect, forget or toggle.
// Every network is listed: the window height stays at six rows and the list
// scrolls inside that area, by wheel or by dragging the slim scrollbar.
class NetworkPanel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Network& network);

    // `dpi` and both rects are screen pixels: the network slot's pointer target
    // and the bar window. The panel is centred on the slot, just below the bar.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx);
    void Hide();
    bool Visible() const { return visible_; }

    // Driven by the bar's existing 250 ms timer: hides the panel once the pointer
    // left the icon, the panel and the gap between them.
    void Tick();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void Reload();
    bool PointInside(const POINT& point) const;
    float Dpi() const;

    // Layout in DIPs, derived from the cached network count. Row rects already
    // carry the scroll offset, so callers never add it again.
    float WidthDip() const;
    float VisibleHeightDip() const;
    float MaxScrollDip() const;
    D2D1_RECT_F ListRectDip(float widthDip) const;
    D2D1_RECT_F RowRectDip(int index, float widthDip) const;
    D2D1_RECT_F ScrollTrackRectDip(float widthDip) const;
    D2D1_RECT_F ScrollHitRectDip(float widthDip) const;
    D2D1_RECT_F ThumbRectDip(float widthDip, float trackHeightDip) const;

    void ScrollTo(float offsetDip);
    void ScrollThumbTo(float yDip);
    int RowAt(float xDip, float yDip) const;

    gfx::Device* device_ = nullptr;
    platform::Network* network_ = nullptr;
    gfx::Surface surface_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> count_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> row_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis_;

    RECT iconPx_{};
    RECT barPx_{};
    std::vector<platform::WifiNetwork> networks_;
    wchar_t countText_[32] = L"";
    int hoverRow_ = -1;
    float scrollDip_ = 0.0f;
    float dragOffsetDip_ = 0.0f;
    bool draggingThumb_ = false;
    bool trackingMouse_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell

#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <string>

#include "gfx/surface.h"

namespace bruma::shell {

// The small label that names a control once the pointer rests on it. One per UI thread (a
// window belongs to the thread that made it). It never takes focus, shows after a short
// delay, and goes away when the pointer leaves, a button is pressed, or Hide() is called.
//
// A window forwards its mouse moves: Hover(text, hint, anchor) with the control under the
// pointer, or Hover(L"", ...) over anything else. `hint` is the hotkey, drawn dimmer.
class Tooltip {
public:
    ~Tooltip();
    bool Create(gfx::Device& device, HINSTANCE instance);

    // `anchor` is the control's rectangle in screen pixels. The same text over the same anchor
    // keeps the timer running instead of restarting it.
    void Hover(const std::wstring& text, const std::wstring& hint, const RECT& anchor);
    void Hide();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    void Show();
    void Paint(int widthPx, int heightPx);

    gfx::Device* device_ = nullptr;
    HWND hwnd_ = nullptr;
    gfx::Surface surface_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> text_;
    std::wstring label_, hint_;
    RECT anchor_{};
    bool pending_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell

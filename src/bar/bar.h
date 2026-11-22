#pragma once
#include <windows.h>
#include <dwrite.h>
#include <wrl/client.h>
#include "../gfx/surface.h"

namespace bar {

// Draws the floating top bar. Owns its text formats and the cached clock string.
class Bar {
public:
    bool Init(gfx::Device& dev);
    bool Paint(gfx::Device& dev, gfx::Surface& surface);

    // Updates the clock; returns true when the rendered text changed.
    bool Tick();

private:
    Microsoft::WRL::ComPtr<IDWriteFactory>    dw_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> ui_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> clock_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;

    wchar_t clockText_[128] = L"";
};

} // namespace bar

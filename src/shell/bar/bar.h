#pragma once
#include <dwrite.h>
#include <wrl/client.h>

#include "gfx/surface.h"

namespace bruma::shell {

// The floating top bar. Owns its text formats and the cached clock strings;
// all geometry comes from ui::ComputeBarLayout.
class Bar {
public:
    bool Init(gfx::Device& device);
    bool Paint(gfx::Device& device, gfx::Surface& surface);

    // Updates the clock; returns true when any rendered text changed.
    bool Tick();

private:
    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> ui_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> clock_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;

    wchar_t clockFull_[128] = L"";
    wchar_t clockShort_[64] = L"";
};

} // namespace bruma::shell

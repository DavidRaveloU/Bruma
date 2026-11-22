#pragma once
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

namespace bruma::gfx {

// Process-wide GPU / Direct2D / DirectComposition device.
// One per process: every composition surface must share the same ID2D1Device
// (see docs/adr/0002-dcomp-device2.md).
struct Device {
    Microsoft::WRL::ComPtr<ID3D11Device> d3d;
    Microsoft::WRL::ComPtr<IDXGIDevice> dxgi;
    Microsoft::WRL::ComPtr<ID2D1Factory1> d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1Device> d2dDevice;
    Microsoft::WRL::ComPtr<IDCompositionDevice> comp;

    bool Create();
};

} // namespace bruma::gfx

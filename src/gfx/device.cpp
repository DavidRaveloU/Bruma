#include "gfx/device.h"

#include "core/log.h"

namespace bruma::gfx {

bool Device::Create() {
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    const D3D_FEATURE_LEVEL wants[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, wants,
                                   _countof(wants), D3D11_SDK_VERSION, d3d.GetAddressOf(),
                                   nullptr, nullptr);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, wants,
                               _countof(wants), D3D11_SDK_VERSION, d3d.GetAddressOf(), nullptr,
                               nullptr);
    }
    if (FAILED(hr)) {
        core::Log(L"gfx: D3D11CreateDevice failed 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }
    if (FAILED(d3d.As(&dxgi))) return false;

    D2D1_FACTORY_OPTIONS options{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
                                 &options,
                                 reinterpret_cast<void**>(d2dFactory.GetAddressOf())))) {
        core::Log(L"gfx: D2D1CreateFactory failed");
        return false;
    }
    if (FAILED(d2dFactory->CreateDevice(dxgi.Get(), d2dDevice.GetAddressOf()))) return false;

    // DCompositionCreateDevice2 with the ID2D1Device is what makes
    // IDCompositionSurface::BeginDraw(ID2D1DeviceContext) work.
    IDCompositionDevice* raw = nullptr;
    HRESULT compHr = DCompositionCreateDevice2(d2dDevice.Get(), __uuidof(IDCompositionDevice),
                                               reinterpret_cast<void**>(&raw));
    if (FAILED(compHr)) {
        core::Log(L"gfx: DCompositionCreateDevice2 failed 0x%08lX, falling back",
                  static_cast<unsigned long>(compHr));
        compHr = DCompositionCreateDevice(dxgi.Get(), __uuidof(IDCompositionDevice),
                                          reinterpret_cast<void**>(&raw));
    }
    if (FAILED(compHr)) {
        core::Log(L"gfx: DCompositionCreateDevice failed 0x%08lX",
                  static_cast<unsigned long>(compHr));
        return false;
    }
    comp.Attach(raw);
    return true;
}

} // namespace bruma::gfx

#include "surface.h"
#include <cstdio>

namespace gfx {

namespace {
void LogHr(const wchar_t* what, HRESULT hr) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, L"C:\\Users\\David\\AppData\\Local\\Temp\\opencode\\bruma.log",
                  L"a, ccs=UTF-8") == 0 && f) {
        fwprintf(f, L"  %s hr=0x%08lX\n", what, static_cast<unsigned long>(hr));
        fclose(f);
    }
}
} // namespace

void LogStage(const wchar_t* what, HRESULT hr) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, L"C:\\Users\\David\\AppData\\Local\\Temp\\opencode\\bruma.log",
                  L"a, ccs=UTF-8") == 0 && f) {
        fwprintf(f, L"  %s hr=0x%08lX\n", what, static_cast<unsigned long>(hr));
        fclose(f);
    }
}

bool Device::Create() {
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    const D3D_FEATURE_LEVEL wants[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, wants,
                                   _countof(wants), D3D11_SDK_VERSION, d3d.GetAddressOf(),
                                   nullptr, nullptr);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, wants,
                               _countof(wants), D3D11_SDK_VERSION, d3d.GetAddressOf(),
                               nullptr, nullptr);
    }
    if (FAILED(hr)) return false;
    if (FAILED(d3d.As(&dxgi))) return false;

    D2D1_FACTORY_OPTIONS opts{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
                                 &opts, reinterpret_cast<void**>(d2dFactory.GetAddressOf())))) {
        return false;
    }
    if (FAILED(d2dFactory->CreateDevice(dxgi.Get(), d2dDevice.GetAddressOf()))) return false;

    IDCompositionDevice* comp = nullptr;
    HRESULT hrComp = DCompositionCreateDevice2(d2dDevice.Get(), __uuidof(IDCompositionDevice),
                                               reinterpret_cast<void**>(&comp));
    if (FAILED(hrComp)) {
        LogStage(L"DCompositionCreateDevice2", hrComp);
        hrComp = DCompositionCreateDevice(dxgi.Get(), __uuidof(IDCompositionDevice),
                                          reinterpret_cast<void**>(&comp));
    }
    if (FAILED(hrComp)) {
        LogStage(L"DCompositionCreateDevice", hrComp);
        return false;
    }
    this->comp.Attach(comp);
    return true;
}

bool Surface::Attach(Device& dev, HWND hwnd, int pxW, int pxH, float dpi) {
    dpi_ = dpi > 0.0f ? dpi : 96.0f;
    target_.Reset();
    visual_.Reset();
    surface_.Reset();

    if (FAILED(dev.comp->CreateTargetForHwnd(hwnd, TRUE, target_.GetAddressOf()))) return false;
    if (FAILED(dev.comp->CreateVisual(visual_.GetAddressOf()))) return false;
    if (FAILED(target_->SetRoot(visual_.Get()))) return false;

    return CreateSurface(dev, pxW, pxH);
}

bool Surface::Resize(Device& dev, int pxW, int pxH) {
    if (pxW == pxW_ && pxH == pxH_ && surface_) return true;
    if (!visual_) return false;
    return CreateSurface(dev, pxW, pxH);
}

bool Surface::CreateSurface(Device& dev, int pxW, int pxH) {
    surface_.Reset();
    pxW_ = pxW > 0 ? pxW : 0;
    pxH_ = pxH > 0 ? pxH : 0;
    if (pxW_ == 0 || pxH_ == 0) return true;

    if (FAILED(dev.comp->CreateSurface(static_cast<UINT>(pxW_), static_cast<UINT>(pxH_),
                                       DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED,
                                       surface_.GetAddressOf()))) {
        return false;
    }
    if (FAILED(visual_->SetContent(surface_.Get()))) return false;
    dev.comp->Commit();
    return true;
}

bool Surface::Detach(Device& dev) {
    surface_.Reset();
    if (visual_) visual_->SetContent(nullptr);
    visual_.Reset();
    target_.Reset();
    pxW_ = pxH_ = 0;
    if (dev.comp) dev.comp->Commit();
    return true;
}

} // namespace gfx

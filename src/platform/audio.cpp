#include "platform/audio.h"

#include "core/log.h"

namespace bruma::platform {

bool Audio::Init() {
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(hr)) {
        core::Log(L"audio: enumerator failed 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }

    Microsoft::WRL::ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, device.GetAddressOf());
    if (FAILED(hr)) {
        core::Log(L"audio: no default render endpoint 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }

    hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void**>(endpoint_.GetAddressOf()));
    if (FAILED(hr)) {
        core::Log(L"audio: activate failed 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }

    valid_ = true;
    BOOL muted = FALSE;
    if (SUCCEEDED(endpoint_->GetMute(&muted))) muted_ = muted != FALSE;
    return true;
}

bool Audio::ToggleMute() {
    if (!valid_) return false;

    const BOOL next = muted_ ? FALSE : TRUE;
    if (FAILED(endpoint_->SetMute(next, nullptr))) {
        core::Log(L"audio: SetMute failed");
        return false;
    }
    muted_ = next != FALSE;
    return true;
}

bool Audio::Poll() {
    if (!valid_) return false;

    BOOL muted = FALSE;
    if (FAILED(endpoint_->GetMute(&muted))) return false;

    const bool next = muted != FALSE;
    if (next == muted_) return false;
    muted_ = next;
    return true;
}

} // namespace bruma::platform

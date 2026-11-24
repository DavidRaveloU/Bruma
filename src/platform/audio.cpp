#include "platform/audio.h"

#include <cmath>

#include "core/log.h"

namespace bruma::platform {

namespace {

constexpr float kLevelEpsilon = 1e-4f;

} // namespace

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
    Poll();
    return true;
}

bool Audio::InitCapture() {
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(enumerator.GetAddressOf()));
    if (FAILED(hr)) {
        core::Log(L"audio: capture enumerator failed 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }

    Microsoft::WRL::ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, device.GetAddressOf());
    if (FAILED(hr)) {
        core::Log(L"audio: no default capture endpoint 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }

    hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void**>(capture_.GetAddressOf()));
    if (FAILED(hr)) {
        core::Log(L"audio: capture activate failed 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }

    captureValid_ = true;
    Poll();
    return true;
}

bool Audio::ToggleMute() {
    if (!valid_) return false;
    return SetMuted(!muted_);
}

bool Audio::SetMuted(bool muted) {
    if (!valid_) return false;

    if (FAILED(endpoint_->SetMute(muted ? TRUE : FALSE, nullptr))) {
        core::Log(L"audio: SetMute failed");
        return false;
    }
    muted_ = muted;
    pendingChange_ = true;
    return true;
}

bool Audio::ToggleMic() {
    if (!captureValid_) return false;

    const bool next = !micMuted_;
    if (FAILED(capture_->SetMute(next ? TRUE : FALSE, nullptr))) {
        core::Log(L"audio: capture SetMute failed");
        return false;
    }
    micMuted_ = next;
    return true;
}

bool Audio::SetLevel(float scalar) {
    if (!valid_) return false;

    if (scalar < 0.0f) scalar = 0.0f;
    if (scalar > 1.0f) scalar = 1.0f;

    if (FAILED(endpoint_->SetMasterVolumeLevelScalar(scalar, nullptr))) {
        core::Log(L"audio: SetMasterVolumeLevelScalar failed");
        return false;
    }
    level_ = scalar;
    pendingChange_ = true;
    return true;
}

bool Audio::Poll() {
    if (!valid_) return false;

    BOOL muted = FALSE;
    if (FAILED(endpoint_->GetMute(&muted))) return false;

    float level = 0.0f;
    if (FAILED(endpoint_->GetMasterVolumeLevelScalar(&level))) level = level_;

    const bool next = muted != FALSE;
    // The endpoint rounds what SetLevel stored, so an exact compare would report a
    // change on the poll that follows every adjustment.
    const bool changed = next != muted_ || std::fabs(level - level_) > kLevelEpsilon;
    muted_ = next;
    level_ = level;

    bool micChanged = false;
    if (captureValid_) {
        BOOL micMuted = FALSE;
        if (SUCCEEDED(capture_->GetMute(&micMuted))) {
            const bool nextMic = micMuted != FALSE;
            micChanged = nextMic != micMuted_;
            micMuted_ = nextMic;
        }
    }
    const bool result = changed || micChanged || pendingChange_;
    pendingChange_ = false;
    return result;
}

} // namespace bruma::platform

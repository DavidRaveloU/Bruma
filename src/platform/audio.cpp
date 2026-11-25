#include "platform/audio.h"

#include <mmreg.h>

#include <functiondiscoverykeys_devpkey.h>

#include <cmath>

#include "core/log.h"

// Undocumented, but stable since Vista and what every audio switcher uses. Only the
// order of the methods matters: SetDefaultEndpoint is the eleventh after IUnknown's.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) IPolicyConfig : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, PINT64, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, PINT64) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&,
                                                       PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&,
                                                       PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};
class __declspec(uuid("870af99c-171d-4f9e-af0d-e63df40c2bc9")) PolicyConfigClient;

namespace bruma::platform {

namespace {

constexpr float kLevelEpsilon = 1e-4f;

// The id of `device`, or empty. CoTaskMemFree'd.
std::wstring IdOf(IMMDevice* device) {
    LPWSTR raw = nullptr;
    if (!device || FAILED(device->GetId(&raw)) || !raw) return {};
    std::wstring id = raw;
    CoTaskMemFree(raw);
    return id;
}

} // namespace

bool Audio::Init() {
    if (!enumerator_) {
        const HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                            IID_PPV_ARGS(enumerator_.GetAddressOf()));
        if (FAILED(hr)) {
            core::Log(L"audio: enumerator failed 0x%08lX", static_cast<unsigned long>(hr));
            return false;
        }
    }
    if (!BindOutput()) return false;

    valid_ = true;
    Poll();
    return true;
}

bool Audio::BindOutput() {
    Microsoft::WRL::ComPtr<IMMDevice> device;
    HRESULT hr = enumerator_->GetDefaultAudioEndpoint(eRender, eConsole, device.GetAddressOf());
    if (FAILED(hr)) {
        core::Log(L"audio: no default render endpoint 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }

    Microsoft::WRL::ComPtr<IAudioEndpointVolume> endpoint;
    hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                          reinterpret_cast<void**>(endpoint.GetAddressOf()));
    if (FAILED(hr)) {
        core::Log(L"audio: activate failed 0x%08lX", static_cast<unsigned long>(hr));
        return false;
    }

    endpoint_ = std::move(endpoint);
    boundId_ = IdOf(device.Get());
    return true;
}

std::vector<core::AudioOutput> Audio::Outputs() const {
    std::vector<core::AudioOutput> outputs;
    if (!enumerator_) return outputs;

    Microsoft::WRL::ComPtr<IMMDevice> current;
    enumerator_->GetDefaultAudioEndpoint(eRender, eConsole, current.GetAddressOf());
    const std::wstring currentId = IdOf(current.Get());

    Microsoft::WRL::ComPtr<IMMDeviceCollection> devices;
    if (FAILED(enumerator_->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE,
                                               devices.GetAddressOf()))) {
        return outputs;
    }
    UINT count = 0;
    devices->GetCount(&count);
    for (UINT i = 0; i < count; ++i) {
        Microsoft::WRL::ComPtr<IMMDevice> device;
        if (FAILED(devices->Item(i, device.GetAddressOf()))) continue;

        core::AudioOutput output;
        output.id = IdOf(device.Get());
        if (output.id.empty()) continue;

        Microsoft::WRL::ComPtr<IPropertyStore> store;
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, store.GetAddressOf()))) {
            PROPVARIANT name;
            PropVariantInit(&name);
            if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &name)) &&
                name.vt == VT_LPWSTR && name.pwszVal) {
                output.name = name.pwszVal;
            }
            PropVariantClear(&name);
        }
        if (output.name.empty()) output.name = output.id;
        output.active = output.id == currentId;
        outputs.push_back(std::move(output));
    }
    return outputs;
}

bool Audio::SetDefaultOutput(const std::wstring& id) {
    if (id.empty()) return false;

    Microsoft::WRL::ComPtr<IPolicyConfig> policy;
    const HRESULT created = CoCreateInstance(__uuidof(PolicyConfigClient), nullptr, CLSCTX_ALL,
                                             IID_PPV_ARGS(policy.GetAddressOf()));
    if (FAILED(created)) {
        core::Log(L"audio: policy config unavailable 0x%08lX", static_cast<unsigned long>(created));
        return false;
    }

    // Each role is its own default; setting all three is what "use this device"
    // means in Settings.
    bool ok = true;
    for (const ERole role : {eConsole, eMultimedia, eCommunications}) {
        const HRESULT hr = policy->SetDefaultEndpoint(id.c_str(), role);
        if (FAILED(hr)) {
            core::Log(L"audio: SetDefaultEndpoint role %d failed 0x%08lX", static_cast<int>(role),
                      static_cast<unsigned long>(hr));
            ok = false;
        }
    }

    // Follow it now rather than on the next poll.
    if (BindOutput()) {
        ++outputRevision_;
        pendingChange_ = true;
    }
    return ok;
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

    // The default output moved (headphones plugged in, Settings, another app):
    // follow it, or the slider would keep driving a device nobody hears.
    Microsoft::WRL::ComPtr<IMMDevice> current;
    if (enumerator_ &&
        SUCCEEDED(enumerator_->GetDefaultAudioEndpoint(eRender, eConsole,
                                                       current.GetAddressOf()))) {
        const std::wstring currentId = IdOf(current.Get());
        if (!currentId.empty() && currentId != boundId_ && BindOutput()) {
            ++outputRevision_;
            pendingChange_ = true;
        }
    }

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

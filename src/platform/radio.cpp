#include "platform/radio.h"

#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "core/log.h"

namespace bruma::platform {

namespace {

using winrt::Windows::Devices::Radios::RadioAccessStatus;
using winrt::Windows::Devices::Radios::RadioKind;
using winrt::Windows::Devices::Radios::RadioState;

} // namespace

struct Radio::Impl {
    winrt::Windows::Devices::Radios::Radio handle{nullptr};
};

Radio::Radio() : impl_(std::make_unique<Impl>()) {}
Radio::~Radio() = default;

bool Radio::Init() {
    available_ = false;
    on_ = false;
    impl_->handle = nullptr;

    try {
        const auto radios = winrt::Windows::Devices::Radios::Radio::GetRadiosAsync().get();
        for (const auto& radio : radios) {
            if (radio.Kind() != RadioKind::WiFi) continue;
            impl_->handle = radio;
            break;
        }
    } catch (const winrt::hresult_error& error) {
        core::Log(L"radio: enumeration failed (0x%08X)", static_cast<unsigned>(error.code()));
        return false;
    }

    if (!impl_->handle) {
        core::Log(L"radio: no Wi-Fi radio found");
        return false;
    }

    available_ = true;
    on_ = impl_->handle.State() == RadioState::On;
    core::Log(L"radio: Wi-Fi radio %s", on_ ? L"on" : L"off");
    return true;
}

void Radio::Shutdown() {
    impl_->handle = nullptr;
    available_ = false;
    on_ = false;
}

bool Radio::SetOn(bool on) {
    if (!impl_->handle) return false;

    RadioAccessStatus status = RadioAccessStatus::Unspecified;
    try {
        status = impl_->handle.SetStateAsync(on ? RadioState::On : RadioState::Off).get();
    } catch (const winrt::hresult_error& error) {
        core::Log(L"radio: set state failed (0x%08X)", static_cast<unsigned>(error.code()));
        return false;
    }

    if (status != RadioAccessStatus::Allowed) {
        core::Log(L"radio: Windows refused the change (status %d)", static_cast<int>(status));
        return false;
    }

    // The read-back is the truth: Windows can accept the call and still end up
    // in another state, and the header must not lie about it.
    on_ = impl_->handle.State() == RadioState::On;
    return true;
}

bool Radio::Poll() {
    if (!impl_->handle) return false;

    const bool next = impl_->handle.State() == RadioState::On;
    if (next == on_) return false;

    on_ = next;
    return true;
}

} // namespace bruma::platform

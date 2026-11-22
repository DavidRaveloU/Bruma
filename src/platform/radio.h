#pragma once

#include <memory>

namespace bruma::platform {

// Wi-Fi radio power. WlanSetInterface with wlan_intf_opcode_radio_state fails
// with ERROR_INVALID_PARAMETER on some machines even when every PHY is passed,
// so the radio is owned through Windows.Devices.Radios instead; WlanAPI keeps
// doing enumeration and profiles.
//
// Init needs the UI thread's apartment-threaded COM: the app calls
// CoInitializeEx in wWinMain, so this never initialises an apartment itself.
class Radio {
public:
    Radio();
    ~Radio();
    Radio(const Radio&) = delete;
    Radio& operator=(const Radio&) = delete;

    // Finds the first Wi-Fi radio. False when there is none or WinRT fails.
    bool Init();

    // Drops the cached handle; call it before CoUninitialize.
    void Shutdown();

    bool Available() const { return available_; }
    bool IsOn() const { return on_; }

    // Asks Windows for a new state. False when there is no radio or Windows
    // refuses the change (policy, or the user's own radio switch).
    bool SetOn(bool on);

    // Re-reads the cached state; true when it changed since the last call.
    bool Poll();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool available_ = false;
    bool on_ = false;
};

} // namespace bruma::platform

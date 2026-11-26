#pragma once
#include <windows.h>

#include <string>
#include <unordered_map>

namespace bruma::platform {

// The app that has the focus, as the name the bar shows. Cheap enough for the bar's
// tick: one GetForegroundWindow, and the executable's version data is read once per
// executable and kept. UI thread only.
class ForegroundApp {
public:
    // Looks again. True when the name changed.
    bool Poll();

    // Empty until something has had the focus.
    const std::wstring& Name() const { return name_; }
    // The window behind the name, for the actions its menu offers; null when the
    // focus is the desktop, a shell surface (Start, search) or nothing known.
    HWND Window() const { return window_; }

private:
    std::wstring NameFor(const std::wstring& exePath);

    std::wstring name_;
    HWND window_ = nullptr;
    std::unordered_map<std::wstring, std::wstring> byPath_;
    DWORD ownPid_ = GetCurrentProcessId();
};

} // namespace bruma::platform

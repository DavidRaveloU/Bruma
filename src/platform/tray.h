#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "core/tray_registry.h"

namespace bruma::platform {

// The system tray. Apps add their icons with Shell_NotifyIcon, which sends the
// request to the window of class "Shell_TrayWnd". Bruma makes its own, above
// Explorer's, so the requests arrive here; each one is also passed on to Explorer
// so the Windows taskbar behind keeps its own list.
//
// Everything runs on the thread that calls Start (it needs a message loop): the
// registry is only ever touched there.
class Tray {
public:
    bool Start(HINSTANCE instance, std::function<void()> changed);
    // `announce` sends TaskbarCreated so apps hand their icons back to Windows.
    void Stop(bool announce = true);

    // Keeps the window the first one apps find, and drops icons whose app is gone.
    void Keepalive();

    const core::TrayRegistry& Registry() const { return registry_; }
    // Grows whenever any icon's picture, tip or presence may have changed.
    unsigned Revision() const { return revision_; }

    // What the icon is called: its tip up to the first line break or colon, or its
    // program's name (see core::TrayStableName). Never empty.
    std::wstring Name(const core::TrayIcon& icon) const;
    // The same name in UTF-8, which is what a choice about the icon is remembered
    // under in the settings file.
    std::string StableName(const core::TrayIcon& icon) const;

    // Delivers a click to the icon's app. `button` is WM_LBUTTONUP or WM_RBUTTONUP,
    // `screen` where the pointer is.
    void Click(const core::TrayId& id, UINT button, POINT screen);

private:
    static LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT OnCopyData(HWND hwnd, WPARAM wParam, LPARAM lParam);
    LRESULT Forward(UINT message, WPARAM wParam, LPARAM lParam) const;
    void Release(const std::vector<core::TrayHandle>& icons) const;

    HWND window_ = nullptr;
    HWND notifyChild_ = nullptr;
    std::function<void()> changed_;
    core::TrayRegistry registry_;
    unsigned revision_ = 0;
};

} // namespace bruma::platform

#include "platform/desktops.h"

#include <windows.h>

#include <shobjidl.h>
#include <wrl/client.h>

#include <vector>

#include "core/log.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops";
constexpr wchar_t kHopClass[] = L"BrumaDesktopHop";

std::vector<std::uint8_t> ReadBinary(HKEY key, const wchar_t* name) {
    DWORD size = 0;
    if (RegQueryValueExW(key, name, nullptr, nullptr, nullptr, &size) != ERROR_SUCCESS || size == 0) {
        return {};
    }
    std::vector<std::uint8_t> data(size);
    if (RegQueryValueExW(key, name, nullptr, nullptr, data.data(), &size) != ERROR_SUCCESS) return {};
    data.resize(size);
    return data;
}

// The desktops' ids in Windows' order: the registry holds them as raw GUIDs.
std::vector<GUID> ReadIds() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return {};
    const std::vector<std::uint8_t> bytes = ReadBinary(key, L"VirtualDesktopIDs");
    RegCloseKey(key);

    std::vector<GUID> ids;
    if (bytes.size() % sizeof(GUID) != 0) return ids;
    for (size_t at = 0; at < bytes.size(); at += sizeof(GUID)) {
        GUID id;
        memcpy(&id, bytes.data() + at, sizeof(GUID));
        ids.push_back(id);
    }
    return ids;
}

// A window of Bruma's own that is never seen: one pixel, fully transparent. Windows
// switches to the desktop of the window that takes the foreground, so putting this
// window on the wanted desktop and activating it goes straight there, with one
// transition instead of one per desktop in between. Only documented calls are used:
// IVirtualDesktopManager::MoveWindowToDesktop works on windows the caller owns.
HWND Hop() {
    static HWND hop = nullptr;
    if (hop && IsWindow(hop)) return hop;

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = DefWindowProcW;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kHopClass;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;

    hop = CreateWindowExW(WS_EX_LAYERED, kHopClass, L"", WS_POPUP, 0, 0, 1, 1,
                          nullptr, nullptr, windowClass.hInstance, nullptr);
    if (hop) SetLayeredWindowAttributes(hop, 0, 0, LWA_ALPHA);
    return hop;
}

bool SwitchStraight(int index) {
    const std::vector<GUID> ids = ReadIds();
    if (index < 0 || index >= static_cast<int>(ids.size())) return false;

    Microsoft::WRL::ComPtr<IVirtualDesktopManager> manager;
    if (FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(manager.GetAddressOf())))) {
        return false;
    }
    const HWND hop = Hop();
    if (!hop) return false;

    // The shell only knows a window once it has been shown, and only then moves it.
    ShowWindow(hop, SW_SHOWNOACTIVATE);
    const HRESULT moved = manager->MoveWindowToDesktop(hop, ids[static_cast<size_t>(index)]);
    Sleep(30);
    GUID placed{};
    manager->GetWindowDesktopId(hop, &placed);
    const bool there = placed == ids[static_cast<size_t>(index)];
    if (FAILED(moved) || !there) {
        core::Log(L"desktops: could not place the hop window (0x%08X, placed %d)",
                  static_cast<unsigned>(moved), there ? 1 : 0);
        ShowWindow(hop, SW_HIDE);
        return false;
    }
    // What Alt+Tab does: activating a window on another desktop through this call
    // switches to that desktop; a plain SetForegroundWindow does not.
    SwitchToThisWindow(hop, TRUE);
    // The switch animates; Explorer writes the new desktop when it starts or ends.
    bool taken = false;
    for (int waited = 0; waited < 1000 && !taken; waited += 50) {
        Sleep(50);
        taken = ReadDesktops().active == index;
    }
    core::Log(L"desktops: hop to %d, %s", index, taken ? L"arrived" : L"did not arrive");
    ShowWindow(hop, SW_HIDE);
    return taken;
}

// Win+Ctrl+Left/Right once per desktop crossed. Each press is sent on its own with a
// short pause, because Windows drops presses that arrive while it is animating.
void SwitchBySteps(int steps) {
    const WORD arrow = steps < 0 ? VK_LEFT : VK_RIGHT;
    const int presses = steps < 0 ? -steps : steps;
    for (int i = 0; i < presses; ++i) {
        INPUT keys[6] = {};
        const WORD held[3] = {VK_LWIN, VK_LCONTROL, arrow};
        for (int k = 0; k < 3; ++k) {
            keys[k].type = INPUT_KEYBOARD;
            keys[k].ki.wVk = held[k];
            keys[5 - k].type = INPUT_KEYBOARD;
            keys[5 - k].ki.wVk = held[k];
            keys[5 - k].ki.dwFlags = KEYEVENTF_KEYUP;
        }
        SendInput(6, keys, sizeof(INPUT));
        if (i + 1 < presses) Sleep(120);
    }
}

} // namespace

core::DesktopState ReadDesktops() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return {};
    const core::DesktopState state = core::DesktopsFromRegistry(ReadBinary(key, L"VirtualDesktopIDs"),
                                                                ReadBinary(key, L"CurrentVirtualDesktop"));
    RegCloseKey(key);
    return state;
}

void SwitchDesktopTo(int index, int from) {
    core::Log(L"desktops: switch %d -> %d", from, index);
    if (index == from) return;
    if (SwitchStraight(index)) return;
    core::Log(L"desktops: direct switch to %d failed, using the shortcut", index);
    SwitchBySteps(index - from);
}

} // namespace bruma::platform

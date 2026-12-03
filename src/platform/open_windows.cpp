#include "platform/open_windows.h"

#include <appmodel.h>
#include <dwmapi.h>

#include <string>

#include "platform/focus.h"

namespace bruma::platform {

namespace {

std::wstring ClassOf(HWND window) {
    wchar_t name[128] = {};
    GetClassNameW(window, name, 128);
    return name;
}

std::wstring PathOf(HANDLE process) {
    wchar_t path[MAX_PATH] = {};
    DWORD length = MAX_PATH;
    return QueryFullProcessImageNameW(process, 0, path, &length) ? std::wstring(path, length) : std::wstring();
}

bool IsSkippedClass(const std::wstring& name) {
    return name == L"Shell_TrayWnd" || name == L"Shell_SecondaryTrayWnd" || name == L"Progman" || name == L"WorkerW" ||
           name == L"Windows.UI.Core.CoreWindow";
}

// What Alt+Tab lists.
bool IsAppWindow(HWND window) {
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) != nullptr) return false;
    const LONG_PTR exStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) && !(exStyle & WS_EX_APPWINDOW)) return false;
    if (GetWindowTextLengthW(window) == 0) return false;
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return false;
    return !IsSkippedClass(ClassOf(window));
}

// A Store app's window is a frame owned by ApplicationFrameHost; the app is the process of the
// CoreWindow inside it.
DWORD OwnerPid(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (ClassOf(window) == L"ApplicationFrameWindow") {
        if (HWND core = FindWindowExW(window, nullptr, L"Windows.UI.Core.CoreWindow", nullptr)) {
            DWORD corePid = 0;
            GetWindowThreadProcessId(core, &corePid);
            if (corePid) pid = corePid;
        }
    }
    return pid;
}

struct Collector {
    std::vector<core::DockWindow>* windows;
    HWND foreground;
    DWORD ownPid;
};

BOOL CALLBACK Collect(HWND window, LPARAM data) {
    auto* collector = reinterpret_cast<Collector*>(data);
    if (!IsAppWindow(window)) return TRUE;
    const DWORD pid = OwnerPid(window);
    // Bruma's own windows (bar, panels, dock) are not apps to list; its file explorer windows are.
    if (pid == 0 || (pid == collector->ownPid && ClassOf(window) != L"BrumaExplorerWindow")) return TRUE;

    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return TRUE; // an elevated app: its path cannot be read, so it cannot be named
    core::DockWindow entry;
    entry.handle = reinterpret_cast<unsigned long long>(window);
    entry.exePath = PathOf(process);
    wchar_t id[256] = {};
    UINT32 idLength = 256;
    // Succeeds only for a packaged process.
    if (GetApplicationUserModelId(process, &idLength, id) == ERROR_SUCCESS && idLength > 1) entry.packaged.assign(id, idLength - 1);
    CloseHandle(process);
    entry.minimized = IsIconic(window) != FALSE;
    entry.active = window == collector->foreground || GetAncestor(collector->foreground, GA_ROOTOWNER) == window;
    collector->windows->push_back(std::move(entry));
    return TRUE;
}

} // namespace

std::vector<core::DockWindow> ListOpenWindows() {
    std::vector<core::DockWindow> windows;
    Collector collector{&windows, GetForegroundWindow(), GetCurrentProcessId()};
    EnumWindows(Collect, reinterpret_cast<LPARAM>(&collector));
    return windows;
}

bool ActivateWindow(HWND window) {
    if (!IsWindow(window)) return false;
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    return BringToFront(window);
}

} // namespace bruma::platform

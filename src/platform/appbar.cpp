#include "platform/appbar.h"

#include <shellapi.h>

#include "core/log.h"
#include "platform/display.h"

namespace bruma::platform {

namespace {

bool IsShellSurface(const wchar_t* cls) {
    return wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0 ||
           wcscmp(cls, L"Shell_TrayWnd") == 0;
}

} // namespace

bool ReserveSpace(HWND hwnd, int heightPx) {
    const RECT monitor = MonitorRect(hwnd);

    APPBARDATA bar{};
    bar.cbSize = sizeof(bar);
    bar.hWnd = hwnd;
    bar.uEdge = ABE_TOP;
    bar.rc = {monitor.left, monitor.top, monitor.right, monitor.top + heightPx};

    SHAppBarMessage(ABM_QUERYPOS, &bar);
    bar.rc.bottom = bar.rc.top + heightPx;

    if (!SHAppBarMessage(ABM_SETPOS, &bar)) {
        core::Log(L"appbar: ABM_SETPOS failed");
        return false;
    }

    SetWindowPos(hwnd, HWND_TOPMOST, bar.rc.left, bar.rc.top, bar.rc.right - bar.rc.left,
                 bar.rc.bottom - bar.rc.top, SWP_NOACTIVATE);
    return true;
}

bool RegisterAppBar(HWND hwnd) {
    APPBARDATA bar{};
    bar.cbSize = sizeof(bar);
    bar.hWnd = hwnd;
    bar.uCallbackMessage = kAppBarMessage;

    if (!SHAppBarMessage(ABM_NEW, &bar)) {
        core::Log(L"appbar: ABM_NEW failed");
        return false;
    }
    return true;
}

void UnregisterAppBar(HWND hwnd) {
    APPBARDATA bar{};
    bar.cbSize = sizeof(bar);
    bar.hWnd = hwnd;
    SHAppBarMessage(ABM_REMOVE, &bar);
}

bool ForegroundIsFullscreen(HWND self) {
    const HWND foreground = GetForegroundWindow();
    if (!foreground || foreground == self || !IsWindowVisible(foreground)) return false;

    // Bruma's own full-screen surfaces (the colour picker, the screenshot overlay) are not an app to
    // get out of the way of: hiding the shell for them made it blink every time one opened.
    DWORD owner = 0;
    GetWindowThreadProcessId(foreground, &owner);
    if (owner == GetCurrentProcessId()) return false;

    wchar_t cls[64]{};
    GetClassNameW(foreground, cls, 64);
    if (IsShellSurface(cls)) return false;

    RECT window{};
    if (!GetWindowRect(foreground, &window)) return false;

    const HMONITOR monitor = MonitorFromWindow(foreground, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return false;

    return window.left <= info.rcMonitor.left && window.top <= info.rcMonitor.top &&
           window.right >= info.rcMonitor.right && window.bottom >= info.rcMonitor.bottom;
}

} // namespace bruma::platform

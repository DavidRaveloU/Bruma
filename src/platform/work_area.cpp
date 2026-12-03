#include "platform/work_area.h"

#include "core/taskbar_state.h"

namespace bruma::platform {

namespace {

int gSide = 0; // px kept free at each side of the primary work area

bool PrimaryInfo(MONITORINFO& info) {
    info.cbSize = sizeof(info);
    return GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &info) != FALSE;
}

// Moves the bottom edge of the primary work area to `bottom`.
bool SetPrimaryBottom(LONG bottom) {
    MONITORINFO info{};
    if (!PrimaryInfo(info)) return false;
    RECT want = info.rcWork;
    want.bottom = bottom;
    want.left = info.rcMonitor.left + gSide;
    want.right = info.rcMonitor.right - gSide;
    if (EqualRect(&want, &info.rcWork)) return false;
    // No SPIF_SENDCHANGE: the broadcast makes Explorer recompute and undo it.
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &want, 0);
    RefitMaximisedWindows();
    return true;
}

} // namespace

bool ReserveBottomOfPrimary(int px) {
    MONITORINFO info{};
    if (!PrimaryInfo(info)) return false;
    return SetPrimaryBottom(info.rcMonitor.bottom - px);
}

void SetPrimarySideMargins(int px) {
    gSide = px > 0 ? px : 0;
    ReapplySideMargins();
}

void ReapplySideMargins() {
    MONITORINFO info{};
    if (PrimaryInfo(info)) SetPrimaryBottom(info.rcWork.bottom);
}

void ReleaseBottomOfPrimary() {
    MONITORINFO info{};
    if (PrimaryInfo(info)) SetPrimaryBottom(info.rcMonitor.bottom);
}

void SetTopOfPrimary(int px) {
    MONITORINFO info{};
    if (!PrimaryInfo(info)) return;
    RECT want = info.rcWork;
    want.top = info.rcMonitor.top + (px > 0 ? px : 0);
    if (EqualRect(&want, &info.rcWork)) return;
    SystemParametersInfoW(SPI_SETWORKAREA, 0, &want, 0);
    RefitMaximisedWindows();
}

void RefitMaximisedWindows() {
    EnumWindows(
        [](HWND window, LPARAM) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            wchar_t name[64] = {};
            GetClassNameW(window, name, 64);
            if (pid == GetCurrentProcessId() || core::IsExplorerTaskbarClass(name) || !IsWindowVisible(window) ||
                !IsZoomed(window)) {
                return TRUE;
            }
            DWORD_PTR ignored = 0;
            SendMessageTimeoutW(window, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0, SMTO_ABORTIFHUNG, 200, &ignored);
            return TRUE;
        },
        0);
}

} // namespace bruma::platform

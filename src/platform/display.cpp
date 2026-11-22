#include "platform/display.h"

namespace bruma::platform {

RECT MonitorRect(HWND hwnd) {
    const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return RECT{0, 0, 0, 0};
    return info.rcMonitor;
}

} // namespace bruma::platform

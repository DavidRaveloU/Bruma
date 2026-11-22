#pragma once
#include <windows.h>

namespace bruma::platform {

// Full bounds (not work area) of the monitor containing `hwnd`, or the primary monitor.
RECT MonitorRect(HWND hwnd);

} // namespace bruma::platform

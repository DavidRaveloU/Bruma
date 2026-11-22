#pragma once
#include <windows.h>

namespace bruma::platform {

// Message the shell sends to the appbar window (lParam carries ABN_*).
inline constexpr UINT kAppBarMessage = WM_APP + 1;

// Registers the window as an appbar and reserves a strip along the top edge.
bool RegisterAppBar(HWND hwnd);

// Reserves (or re-reserves) `heightPx` at the top of the window's monitor.
bool ReserveSpace(HWND hwnd, int heightPx);

// Releases the reserved strip. Must be called before the window is destroyed.
void UnregisterAppBar(HWND hwnd);

// True when the foreground window covers its monitor edge to edge.
bool ForegroundIsFullscreen(HWND self);

} // namespace bruma::platform

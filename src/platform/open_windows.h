#pragma once
#include <windows.h>

#include <vector>

#include "core/dock_model.h"

namespace bruma::platform {

// The windows an Alt+Tab list would show, topmost first: visible, not cloaked (a window on another
// virtual desktop or a suspended Store app is), not owned, not a tool window, with a title, and
// not Bruma's own. Each carries the app behind it: for a Store app that is the real process behind
// ApplicationFrameHost, with its AppUserModelID.
std::vector<core::DockWindow> ListOpenWindows();

// Brings `window` to the front, restoring it first when it is minimised. Works although Bruma
// does not own the foreground.
bool ActivateWindow(HWND window);

} // namespace bruma::platform

#pragma once
#include <windows.h>

#include "core/window_menu.h"

namespace bruma::platform {

// What `window` lets the user do, from its style and zoom state.
core::WindowTraits ReadWindowTraits(HWND window);

// Asks `window` to do `action` the way its own title-bar buttons do, with a
// WM_SYSCOMMAND. Close therefore goes through the app (which may ask to save)
// instead of ending the process. Returns false when the window is gone or the
// message could not be posted (a window of an elevated app refuses it).
bool PerformWindowAction(HWND window, core::WindowAction action);

} // namespace bruma::platform

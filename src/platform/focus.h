#pragma once
#include <windows.h>

namespace bruma::platform {

// Brings a window to the foreground even when the calling process does not
// currently own the foreground.
//
// SetForegroundWindow is refused for a process that is not the foreground owner.
// Attaching to the foreground thread's input queue for the duration of the call
// makes it legal; the attachment is always released, even on failure.
bool BringToFront(HWND hwnd);

} // namespace bruma::platform

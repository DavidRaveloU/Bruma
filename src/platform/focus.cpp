#include "platform/focus.h"

#include "core/log.h"

namespace bruma::platform {

bool BringToFront(HWND hwnd) {
    if (!hwnd) return false;

    const HWND foreground = GetForegroundWindow();
    if (foreground == hwnd) return true;

    const DWORD foregroundThread =
        foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    const DWORD currentThread = GetCurrentThreadId();

    bool attached = false;
    if (foregroundThread && foregroundThread != currentThread) {
        attached = AttachThreadInput(currentThread, foregroundThread, TRUE) != FALSE;
    }
    BOOL ok = SetForegroundWindow(hwnd);
    if (!ok) {
        // Documented SetForegroundWindow is refused when the caller does not own
        // the foreground; SwitchToThisWindow is exported by user32 for exactly
        // this case and is what makes a system dialog opened from a flyout usable
        // without the user clicking elsewhere first.
        SwitchToThisWindow(hwnd, TRUE);
        ok = GetForegroundWindow() == hwnd;
    }
    if (ok) SetActiveWindow(hwnd);

    if (attached) AttachThreadInput(currentThread, foregroundThread, FALSE);

    if (!ok) core::Log(L"focus: SetForegroundWindow refused for %p", hwnd);
    return ok != FALSE;
}

} // namespace bruma::platform

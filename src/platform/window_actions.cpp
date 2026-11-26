#include "platform/window_actions.h"

namespace bruma::platform {

core::WindowTraits ReadWindowTraits(HWND window) {
    core::WindowTraits traits;
    const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
    traits.canMinimize = (style & WS_MINIMIZEBOX) != 0;
    traits.canMaximize = (style & WS_MAXIMIZEBOX) != 0;
    traits.maximized = IsZoomed(window) != FALSE;
    return traits;
}

bool PerformWindowAction(HWND window, core::WindowAction action) {
    if (!window || !IsWindow(window)) return false;

    WPARAM command = SC_CLOSE;
    switch (action) {
    case core::WindowAction::Minimize:
        command = SC_MINIMIZE;
        break;
    case core::WindowAction::Maximize:
        command = SC_MAXIMIZE;
        break;
    case core::WindowAction::Restore:
        command = SC_RESTORE;
        break;
    case core::WindowAction::Close:
        break;
    }
    return PostMessageW(window, WM_SYSCOMMAND, command, 0) != FALSE;
}

} // namespace bruma::platform

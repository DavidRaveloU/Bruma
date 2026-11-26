#pragma once
#include <vector>

namespace bruma::core {

enum class WindowAction { Minimize, Maximize, Restore, Close };

// What a window lets the user do to it, read from its style.
struct WindowTraits {
    bool canMinimize = true;
    bool canMaximize = true;
    bool maximized = false;
};

// The actions the focused-app menu offers for a window, in order: minimize and
// maximize only where the window has those buttons (a maximized window offers
// Restore in place of Maximize), and Close always.
std::vector<WindowAction> WindowMenu(const WindowTraits& traits);

} // namespace bruma::core

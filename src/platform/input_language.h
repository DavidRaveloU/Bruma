#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <windows.h>

namespace bruma::platform {

// One installed keyboard layout.
struct InputLayout {
    std::uintptr_t handle = 0; // the HKL
    std::wstring name;         // "Spanish (Latin America)", in the user's language
    bool active = false;       // the one `target` is typing with
};

// The installed layouts, in Windows' own order, and which one `target` (the window being
// typed into) uses. Layouts belong to a thread, so the focused window decides.
std::vector<InputLayout> InputLayouts(HWND target);

// Asks `target` to take the layout; the window applies it as if the user had switched.
void SwitchInputLayout(HWND target, std::uintptr_t handle);

} // namespace bruma::platform

#pragma once
#include "core/desktops.h"

namespace bruma::platform {

// The virtual desktops, read from the values Explorer keeps under
// HKCU\...\Explorer\VirtualDesktops. Two small registry reads, cheap enough for the
// bar's tick, and no undocumented COM interface (whose GUIDs change between Windows
// builds). Count 0 when Explorer has not written them yet.
core::DesktopState ReadDesktops();

// Goes straight to desktop `index`, without passing through the ones in between,
// by activating a window of Bruma's own placed on that desktop (documented calls
// only). If that fails, `from` (the current desktop) lets it fall back to pressing
// Win+Ctrl+Left/Right once per desktop crossed.
void SwitchDesktopTo(int index, int from);

} // namespace bruma::platform

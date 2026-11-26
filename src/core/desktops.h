#pragma once
#include <cstdint>
#include <vector>

namespace bruma::core {

struct DesktopState {
    int count = 0;  // 0 when unknown
    int active = 0; // index of the current desktop, in Windows' order
};

// The virtual desktops as Explorer records them: `ids` is the VirtualDesktopIDs value
// (one 16-byte GUID per desktop, in order) and `current` the 16-byte
// CurrentVirtualDesktop value. A value that is not a whole number of GUIDs is
// unknown; a current desktop that is not in the list counts as the first.
DesktopState DesktopsFromRegistry(const std::vector<std::uint8_t>& ids,
                                  const std::vector<std::uint8_t>& current);

} // namespace bruma::core

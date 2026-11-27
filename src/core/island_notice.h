#pragma once
#include <string>
#include <vector>

#include "core/bluetooth_device.h"

namespace bruma::core {

// How long a notice holds the collapsed island before the island goes back to what it was
// showing.
inline constexpr long long kIslandNoticeMs = 3000;

// What the island says for a moment: a device connected, something was copied.
struct IslandNotice {
    std::wstring glyph;  // a Segoe Fluent Icons glyph
    std::wstring title;  // "AirPods Pro", "Copied"
    std::wstring detail; // "Connected", the copied text

    bool operator==(const IslandNotice&) const = default;
};

// Tells which devices a read brought online that were not connected in the read before (and,
// through Left, which went away), so a notice is shown once per connection and never for what was already connected at
// startup (the first read only primes it).
class ConnectionTracker {
public:
    // Names of the devices that just connected, in list order. A device is one physical
    // device however many radios list it; a device without a name is never announced.
    std::vector<std::wstring> Observe(const std::vector<BluetoothDeviceInfo>& devices);

    // The names of the devices the last Observe found no longer connected (switched off, out of
    // range, removed), by the name they had while connected.
    const std::vector<std::wstring>& Left() const { return left_; }

private:
    struct Link {
        std::wstring key; // DeviceKeyFromId
        std::wstring name;
    };
    std::vector<Link> connected_;
    std::vector<std::wstring> left_;
    bool primed_ = false;
};

// The drive letters a WM_DEVICECHANGE unit mask names, in order: bit 0 is A:, bit 25 is Z:.
std::wstring DriveLettersFromMask(unsigned long mask);

// What the island shows of copied text: one line, whitespace runs folded to a single space,
// cut with an ellipsis past `maxChars`. Empty when the text holds nothing visible.
std::wstring ClipboardGlance(const std::wstring& text, std::size_t maxChars = 60);

} // namespace bruma::core

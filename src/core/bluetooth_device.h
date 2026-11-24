#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// One paired Bluetooth device, as Windows reports it. `id` is the device
// interface id: stable across reboots, and what an action (pair, unpair) is
// addressed to. It is not the device's identity, though: a dual-mode device has
// one id per radio, so rows are matched by `DeviceKeyFromId`.
struct BluetoothDeviceInfo {
    std::wstring id;
    std::wstring name;
    bool connected = false;
    bool paired = false;

    // Field-wise identity: what "the same device" means for a repaint decision.
    friend bool operator==(const BluetoothDeviceInfo&, const BluetoothDeviceInfo&) = default;
};

// No adapter at all is not the same as an adapter that is switched off: the
// panel says something different for each.
enum class BluetoothAdapterState {
    Unavailable,
    Off,
    On,
};

// Turns whatever Windows enumerated into the one list the panel draws: one row
// per physical device, connected devices first, then by name so the order does
// not dance between scans. Windows promises neither order, nor uniqueness, nor
// that a device arrives once, and this is the only place that decides any of it.
void NormalizeDevices(std::vector<BluetoothDeviceInfo>& devices);

// The identity of the physical device behind an interface id. A dual-mode device
// is enumerated twice, once per radio, under two ids that only share the
// Bluetooth address; this is what lets the list see one device. Ids whose tail is
// not a Bluetooth address keep themselves as their key, so two devices are never
// merged on a guess.
std::wstring DeviceKeyFromId(const std::wstring& id);

// Windows reports IsPaired() == false for devices that are demonstrably paired
// and in use (an Xbox controller on BLE is one). A live link is proof of a
// pairing, so the flag the panel shows is the OR of the two readings.
bool IsPairedState(bool reportedPaired, bool connected);

// True when the scan view may offer this row: a device that is paired, or one
// with a live link, is not something to ask the user to pair. An empty id is not
// actionable either.
bool IsPairCandidate(const BluetoothDeviceInfo& device);

// True when `id` names a device already in `devices`, compared by identity rather
// than by string: the paired list can carry the classic id of a device the scan
// found over LE. The scan offers a device precisely because it is not in the
// paired list, and Windows' own selector cannot be trusted to exclude it.
bool ContainsDevice(const std::vector<BluetoothDeviceInfo>& devices, const std::wstring& id);

// True when both lists carry the same devices in the same order. Poll() uses it
// to tell a repaint from an unchanged scan; comparing raw enumerations instead
// would report a change on every read because their order is arbitrary.
bool SameDevices(const std::vector<BluetoothDeviceInfo>& left,
                 const std::vector<BluetoothDeviceInfo>& right);

} // namespace bruma::core

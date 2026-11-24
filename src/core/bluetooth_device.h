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

// True when the row is a device Windows calls paired. A live link counts, because
// Windows reports `IsPaired == false` for a connected controller.
//
// This exists because the selector that builds the paired list is not a paired
// filter: `GetDeviceSelectorFromPairingState(true)` expands to
// "(IsPaired:=True OR Bluetooth.IssueInquiry:=False)", so it also answers with
// every device Windows merely has cached. The row's own reading is the truth.
bool IsPairedRow(const BluetoothDeviceInfo& device);

// Drops every row Windows does not call paired, preserving the order it had.
// Applied to the paired list after NormalizeDevices: a row that survives a
// removal is exactly what makes "Remove device" look like it did nothing.
void KeepOnlyPaired(std::vector<BluetoothDeviceInfo>& devices);

// Every id Windows may know this physical device under, the given one first: a
// dual-mode device is two association endpoints with two ids, and Windows keeps
// the pairing on whichever one it likes (the Xbox controller answers
// AlreadyUnpaired on its LE id, which is why one attempt removed nothing).
// Removal asks all of them. Ids of other devices are never included, and an id
// that appears twice in `known` appears once.
std::vector<std::wstring> UnpairTargets(const std::wstring& id,
                                        const std::vector<BluetoothDeviceInfo>& known);

// The scan's rows minus everything the paired list already shows, order kept.
// The paired list changes while an inquiry runs, so the filter is applied when
// the result lands instead of when the inquiry starts.
std::vector<BluetoothDeviceInfo> WithoutPaired(std::vector<BluetoothDeviceInfo> discovered,
                                               const std::vector<BluetoothDeviceInfo>& paired);

// The same AQS selector with the inquiry turned off, so Windows answers from what
// it has already seen instead of scanning the air for thirty seconds.
//
// `GetDeviceSelectorFromPairingState(false)` expands to
// "(System.Devices.Aep.IsPaired:=...#False OR System.Devices.Aep.Bluetooth.IssueInquiry:=...#True)",
// and that OR is the whole inquiry: measured on this machine at 30.013 s classic
// and 30.015 s LE. Rewritten to an AND on IssueInquiry:=False the same query
// answers in milliseconds with the devices Windows already detected — the
// controller the user was just notified about is one of them. A selector with no
// IssueInquiry clause is returned unchanged, and so is one that already asks for
// no inquiry.
std::wstring WithoutInquiry(const std::wstring& selector);

// True when both lists carry the same devices in the same order. Poll() uses it
// to tell a repaint from an unchanged scan; comparing raw enumerations instead
// would report a change on every read because their order is arbitrary.
bool SameDevices(const std::vector<BluetoothDeviceInfo>& left,
                 const std::vector<BluetoothDeviceInfo>& right);

} // namespace bruma::core

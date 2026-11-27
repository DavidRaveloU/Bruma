#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/bluetooth_device.h"
#include "core/bluetooth_panel.h"

namespace bruma::platform {

// A pairing or un-pairing attempt. One runs at a time, on a worker thread,
// because Windows takes seconds to answer and the bar must keep painting.
enum class DeviceOperation { None, Pairing, Unpairing };
enum class OperationState { Idle, Running, Succeeded, Failed };

struct DeviceOperationStatus {
    DeviceOperation operation = DeviceOperation::None;
    OperationState state = OperationState::Idle;
    core::PairFailure failure = core::PairFailure::None;
    // Only meaningful for Unpairing: how the removal ended once Windows was asked
    // again whether the device is still there. `failure` is not used for it.
    core::RemovalOutcome removal = core::RemovalOutcome::Removed;
    std::wstring id;
};

// Bluetooth adapter power and the paired-device list. The radio comes from
// Windows.Devices.Radios, the list from a DeviceWatcher over
// Windows.Devices.Enumeration, both through C++/WinRT.
//
// Windows files a device under the radio it speaks and no selector crosses the
// line, so every enumeration here asks twice: classic (BR/EDR) devices are
// BluetoothDevice, Bluetooth LE ones are BluetoothLEDevice. An Xbox controller is
// LE, and a panel that only asks the classic question does not see it at all.
//
// Init needs the UI thread's apartment-threaded COM, like Radio: the app calls
// CoInitializeEx in wWinMain, so this never initialises an apartment itself.
// The watcher reports on an SDK-owned thread; its callbacks only queue ids, and
// Poll() turns them into a list on the UI thread.
//
// Every failure is logged and leaves the model empty instead of throwing: a
// machine without a Bluetooth radio is a normal state, not an error.
class Bluetooth {
public:
    Bluetooth();
    ~Bluetooth();
    Bluetooth(const Bluetooth&) = delete;
    Bluetooth& operator=(const Bluetooth&) = delete;

    // Called once, after the network. False when neither a radio nor the device
    // watcher could be obtained; the object stays usable and reports no devices.
    bool Init();

    // Stops the watcher and releases every handle; call it before CoUninitialize.
    void Shutdown();

    // Something about the machine's devices changed (a device node came or went), which is
    // often a connection the watcher does not report: read the list at the next Poll.
    void Nudge() { NoteChange(nullptr); }

    // Drains what the watcher reported and re-reads the paired list when
    // something arrived. True when the adapter state or the list changed.
    // `panelVisible` asks for the panel's own cadence as well: while it is on
    // screen the list and every device's connection status are re-read on the
    // visible interval, because a device powering off raises no watcher event.
    bool Poll(bool panelVisible = false);

    // Reads the paired list and every device's ConnectionStatus now, outside the
    // panel's cadence. tools/bt_probe uses it to time one read; the panel does
    // not call it.
    bool RefreshNow();

    // UI thread only: the watcher thread never writes either of these.
    core::BluetoothAdapterState Adapter() const { return adapter_; }
    const std::vector<core::BluetoothDeviceInfo>& Devices() const { return devices_; }

    // Asks Windows for a new adapter state. False when there is no radio or
    // Windows refuses the change (policy, or the user's own radio switch).
    bool SetAdapterOn(bool on);

    // Nearby devices that are not paired, as Windows can see them right now.
    //
    // A scan is three reads, none of them on the UI thread and all folded into one
    // list:
    //  - BLE advertisements, which is the fast path: measured here, a controller's
    //    advertisement arrives ~165 ms into a scan and resolves to its device id in
    //    39 ms, while an association-endpoint inquiry reports nothing before its
    //    window closes thirty seconds later.
    //  - The AEP inquiry, watched rather than waited on, for classic (BR/EDR)
    //    devices and for LE ones that do not advertise while unpaired. It bounds
    //    the scan at its ~30 s window.
    //  - A cached AEP read with the inquiry turned off (core::WithoutInquiry):
    //    cheap, and empty in practice, so it is never relied on.
    // Results land as they arrive: StartScan begins a scan, StopScan abandons it,
    // Scanning() says whether one is in flight, Discovered() is the newest answer,
    // and Poll() reports when one lands. Only meaningful with the adapter on.
    bool StartScan();
    // Abandons the scan in flight and forgets its rows: the answers stop being
    // anyone's, and the worker closes its watchers on its next tick. What the
    // panel does when its scan view closes, so a radio is not left searching for
    // devices nobody is looking at.
    void StopScan();
    bool Scanning() const;
    const std::vector<core::BluetoothDeviceInfo>& Discovered() const { return discovered_; }

    // Starts one attempt. False when the id is empty, another attempt runs, or
    // the adapter is off. Pairing registers the confirm-only ceremony, which the
    // parameterless PairAsync cannot do and which every device that asks to be
    // confirmed needs, and retries a transient refusal (core::ShouldRetryPair).
    // Unpairing asks every endpoint of the device (core::UnpairTargets) and then
    // Windows, because AlreadyUnpaired is not a removal. The result arrives
    // through Operation(); Poll() is what folds it into the device list.
    bool Pair(const std::wstring& id);
    bool Unpair(const std::wstring& id);

    // Snapshot of the last attempt: the UI thread reads it every tick.
    DeviceOperationStatus Operation() const;

    // The panel acknowledges a finished attempt so it is not applied twice.
    void ClearOperation();

private:
    bool StartOperation(const std::wstring& id, DeviceOperation operation);
    // Applies a fresh adapter reading. A radio that came back is not the radio
    // that left: its watchers stopped with it, and Windows enumerates the
    // pairings again a moment later, so both the watcher and the list have to be
    // restarted rather than read once. True when the state moved.
    bool NoteAdapter(core::BluetoothAdapterState now);
    void RestartWatcher();
    void ResolveRadio();
    core::BluetoothAdapterState CurrentState();
    bool RefreshDevices();
    void StartWatcher();
    void StopWatcher();

    // Runs on the watcher's thread: appends one id and marks the list dirty.
    void NoteChange(const wchar_t* id);

    struct Impl;
    std::unique_ptr<Impl> impl_;

    core::BluetoothAdapterState adapter_ = core::BluetoothAdapterState::Unavailable;
    std::vector<core::BluetoothDeviceInfo> devices_;
    std::vector<core::BluetoothDeviceInfo> discovered_;
};

} // namespace bruma::platform

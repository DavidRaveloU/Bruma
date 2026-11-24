#include "core/bluetooth_panel.h"

#include <algorithm>
#include <utility>

namespace bruma::core {

BluetoothNotice NoticeFor(BluetoothAdapterState adapter, std::size_t pairedCount) {
    // The adapter's state outranks the rows: with the radio off the list is
    // empty by construction, and a stale row would read as reachable.
    switch (adapter) {
    case BluetoothAdapterState::Unavailable:
        return BluetoothNotice::NoAdapter;
    case BluetoothAdapterState::Off:
        return BluetoothNotice::AdapterOff;
    case BluetoothAdapterState::On:
        break;
    }
    return pairedCount == 0 ? BluetoothNotice::NoPairedDevices : BluetoothNotice::None;
}

const wchar_t* NoticeText(BluetoothNotice notice) {
    switch (notice) {
    case BluetoothNotice::NoAdapter:
        return L"No Bluetooth adapter";
    case BluetoothNotice::AdapterOff:
        return L"Bluetooth is off";
    case BluetoothNotice::NoPairedDevices:
        return L"No paired devices";
    case BluetoothNotice::None:
        break;
    }
    return L"";
}

const wchar_t* DeviceStateText(const BluetoothDeviceInfo& device) {
    return device.connected ? L"Connected" : L"Paired";
}

const wchar_t* PairFailureText(PairFailure failure) {
    switch (failure) {
    case PairFailure::Denied:
        return L"Windows did not allow pairing this device";
    case PairFailure::NotReady:
        return L"The device did not answer; keep it close and try again";
    case PairFailure::AlreadyPaired:
        return L"The device was paired in the meantime";
    case PairFailure::ConnectionFailed:
        return L"Pairing failed; try again";
    case PairFailure::None:
        break;
    }
    return L"";
}

void PairingSession::BeginScan() {
    phase = PairingPhase::Scanning;
    failure = PairFailure::None;
    pendingId.clear();
    pendingName.clear();
    discovered.clear();
}

void PairingSession::ReplaceDiscovered(std::vector<BluetoothDeviceInfo> devices) {
    for (BluetoothDeviceInfo& device : devices) {
        // A row in the scan view means "in range, not paired": whatever Windows
        // reported about the link belongs to a pairing that no longer exists.
        device.connected = false;
        device.paired = false;
    }

    // The paired list's rule, reused: one row per id, ordered by name.
    NormalizeDevices(devices);
    discovered = std::move(devices);
}

bool PairingSession::BeginPair(const std::wstring& id, const std::wstring& name) {
    // Only the scan view offers devices, and it keeps offering them after a
    // failure: the retry is a click on the row that is already on screen. One
    // attempt at a time, so a second click cannot replace the running one.
    if (phase != PairingPhase::Scanning && phase != PairingPhase::Failed) return false;
    if (id.empty()) return false;

    phase = PairingPhase::Pairing;
    failure = PairFailure::None;
    pendingId = id;
    pendingName = name;
    return true;
}

void PairingSession::Succeed() {
    // Only a running attempt can succeed. A result that arrives after Cancel
    // belongs to nobody, and a failure already shown is the user's to dismiss:
    // neither may reopen the paired list under their feet.
    if (phase != PairingPhase::Pairing) return;

    phase = PairingPhase::Idle;
    failure = PairFailure::None;
    pendingId.clear();
    pendingName.clear();
    discovered.clear();
}

void PairingSession::Fail(PairFailure reason) {
    if (phase != PairingPhase::Pairing) return;

    // Finished with no reason is a pairing that worked; there is no failure
    // sentence for "none" and pretending otherwise would show an empty line.
    if (reason == PairFailure::None) {
        Succeed();
        return;
    }

    phase = PairingPhase::Failed;
    failure = reason;
}

void PairingSession::Cancel() {
    phase = PairingPhase::Idle;
    failure = PairFailure::None;
    pendingId.clear();
    pendingName.clear();
    discovered.clear();
}

} // namespace bruma::core

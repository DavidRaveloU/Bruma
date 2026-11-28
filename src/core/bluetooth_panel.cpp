#include "core/bluetooth_panel.h"

#include <algorithm>
#include <utility>

#include "core/i18n.h"

namespace bruma::core {

using i18n::Format;
using i18n::Tr;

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
        return Tr(L"No Bluetooth adapter");
    case BluetoothNotice::AdapterOff:
        return Tr(L"Bluetooth is off");
    case BluetoothNotice::NoPairedDevices:
        return Tr(L"No paired devices");
    case BluetoothNotice::None:
        break;
    }
    return L"";
}

const wchar_t* DeviceStateText(const BluetoothDeviceInfo& device) {
    return device.connected ? Tr(L"Connected") : Tr(L"Not connected");
}

bool VisibleRefresh::Due(bool visible, unsigned long long nowMs) {
    // Hidden is not a slower cadence: the visible read is the panel's alone, and
    // forgetting the last one is what makes a reopen read at once.
    if (!visible) {
        hasRead_ = false;
        return false;
    }

    // A clock that went backwards underflows into a large elapsed time, which
    // reads: being one read early costs less than a row that never moves.
    if (hasRead_ && nowMs - lastReadMs_ < kVisibleRefreshMs) return false;

    lastReadMs_ = nowMs;
    hasRead_ = true;
    return true;
}

const wchar_t* PairFailureText(PairFailure failure) {
    switch (failure) {
    case PairFailure::Denied:
        return Tr(L"Windows did not allow pairing this device");
    case PairFailure::NotReady:
        return Tr(L"The device did not answer; keep it close and try again");
    case PairFailure::AlreadyPaired:
        return Tr(L"The device was paired in the meantime");
    case PairFailure::ConnectionFailed:
        return Tr(L"Pairing failed; try again");
    case PairFailure::NeedsPin:
        return Tr(L"This device asks for a PIN; pair it in Windows Settings");
    case PairFailure::None:
        break;
    }
    return L"";
}

RemovalOutcome DecideRemoval(bool refused, bool stillPaired) {
    // A refusal is the most actionable thing Windows said: retrying, or looking
    // again, is not the advice that helps. Without one, the list is the evidence:
    // a row that came back is a device that is still paired, whatever status the
    // attempt reported (AlreadyUnpaired is what made this necessary).
    if (refused) return RemovalOutcome::Refused;
    return stillPaired ? RemovalOutcome::StillPaired : RemovalOutcome::Removed;
}

std::wstring RemovalSentence(RemovalOutcome outcome, const std::wstring& name) {
    // A row can arrive without a name; a sentence with a hole in it reads worse
    // than one that says "the device".
    const std::wstring subject = name.empty() ? std::wstring(Tr(L"the device")) : name;

    switch (outcome) {
    case RemovalOutcome::Refused:
        return Format(Tr(L"Windows did not allow removing {0}"), {subject});
    case RemovalOutcome::StillPaired:
        return Format(Tr(L"{0} is still paired in Windows"), {subject});
    case RemovalOutcome::Removed:
        break;
    }
    return L"";
}

bool ShouldRetryPair(unsigned attemptsMade, bool transientFailure) {
    // A transient refusal is often the first attempt on a device Windows has only
    // just seen; a denial or a PIN request never improves by trying again.
    return transientFailure && attemptsMade >= 1 && attemptsMade < kPairAttempts;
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

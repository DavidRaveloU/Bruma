#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/bluetooth_device.h"

namespace bruma::core {

// What the panel says when its list has no rows. No adapter, an adapter that is
// switched off and an adapter with nothing paired are three different situations
// and each one has its own sentence: a panel that says "no devices" for a radio
// that is off would be lying about what the user can do next.
enum class BluetoothNotice {
    None,
    NoAdapter,
    AdapterOff,
    NoPairedDevices,
};

BluetoothNotice NoticeFor(BluetoothAdapterState adapter, std::size_t pairedCount);
const wchar_t* NoticeText(BluetoothNotice notice);

// A row's second line: the device's real link state, as Windows reports it.
// "Paired" would name the pairing, not the link; a paired device that is off is
// still paired and the row has to say it is not connected.
const wchar_t* DeviceStateText(const BluetoothDeviceInfo& device);

// How often the visible panel re-reads the paired list and every device's link
// state. A controller powering off raises no watcher event on this machine, so
// the only way the row stops saying "Connected" is a read; one read costs about
// 15 ms here, so this is a second, not the bar's 250 ms tick.
constexpr unsigned kVisibleRefreshMs = 1000;

// The visible panel's cadence, with tests: one read per kVisibleRefreshMs while
// it is on screen, never while it is hidden, and a burst of watcher reports
// coalesces behind the interval instead of stacking enumerations. Hiding resets
// it, so opening the panel reads at once instead of trusting a stale list.
class VisibleRefresh {
public:
    // One look from the bar's tick. True when the list must be read now.
    bool Due(bool visible, unsigned long long nowMs);

private:
    bool hasRead_ = false;
    unsigned long long lastReadMs_ = 0;
};

// The panel's body. Idle shows the paired devices; every other phase shows the
// scan view, because that is what the user asked for by pressing Pair.
enum class PairingPhase {
    Idle,
    Scanning,
    Pairing,
    Failed,
};

// Why a pairing attempt failed, translated from the Windows result by the
// platform layer. The panel owns the sentence, never the status code.
enum class PairFailure {
    None,
    Denied,
    NotReady,
    AlreadyPaired,
    ConnectionFailed,
    // The device asks for a PIN or a code the panel has no way to collect. It is
    // not a denial and not a "try again": Windows Settings is the only place that
    // can finish it, and the sentence says so.
    NeedsPin,
};

const wchar_t* PairFailureText(PairFailure failure);

// How one removal ended. Windows' own status is not enough: it answers
// AlreadyUnpaired for a device it still lists as paired, and reporting that as a
// success is what made "Remove device" look broken. The outcome is decided from
// what the attempts said *and* from what Windows still reports afterwards.
enum class RemovalOutcome {
    Removed,
    Refused,
    StillPaired,
};

RemovalOutcome DecideRemoval(bool refused, bool stillPaired);

// The list's one status line for a removal. Empty when the device is gone.
std::wstring RemovalSentence(RemovalOutcome outcome, const std::wstring& name);

// Pairing is retried this many times: Windows answers NotReadyToPair for the
// first attempt on a device it has only just seen, and the second one works.
constexpr unsigned kPairAttempts = 3;

// True when the attempt that just failed is worth another one: transient
// refusals only, and never past kPairAttempts.
bool ShouldRetryPair(unsigned attemptsMade, bool transientFailure);

// The scan view's whole state: which nearby devices Windows has reported, which
// one is being paired, and why the last attempt failed. Pure data and
// transitions; the panel copies the platform's result into it and paints it.
struct PairingSession {
    PairingPhase phase = PairingPhase::Idle;
    PairFailure failure = PairFailure::None;

    // The device the running attempt belongs to, copied at BeginPair: the list
    // may be rebuilt while the attempt runs.
    std::wstring pendingId;
    std::wstring pendingName;

    // Unpaired devices Windows reports as present, one row per id.
    std::vector<BluetoothDeviceInfo> discovered;

    // Opens the scan view: no results and no stale failure from a previous run.
    void BeginScan();

    // The whole result of one scan. Replacing instead of appending is what makes
    // a device that walked out of range leave the list; the order is the paired
    // list's rule (name, id tie-break), so rows never dance between scans.
    void ReplaceDiscovered(std::vector<BluetoothDeviceInfo> devices);

    // Scanning -> Pairing for `id`. False when no scan is open, the id is empty,
    // or the click arrived while another attempt was already running.
    bool BeginPair(const std::wstring& id, const std::wstring& name);

    // The attempt succeeded: back to the paired list, scan results forgotten.
    void Succeed();

    // The attempt failed: the scan view stays open with the reason visible and
    // the pending device kept, so the user can retry it. A result that arrives
    // after Cancel or after success is ignored instead of resurrecting an error.
    void Fail(PairFailure reason);

    // Back to the paired list from any phase. What a late result must not undo.
    void Cancel();

    // True while the body is the scan view instead of the paired list.
    bool ScanOpen() const { return phase != PairingPhase::Idle; }

    // True while an attempt runs: the list is inert and Cancel is the only live
    // control.
    bool Attempting() const { return phase == PairingPhase::Pairing; }
};

} // namespace bruma::core

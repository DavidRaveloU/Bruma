#include "check.h"

#include <cwchar>
#include <string>
#include <vector>

#include "core/bluetooth_panel.h"

using bruma::core::BluetoothAdapterState;
using bruma::core::BluetoothDeviceInfo;
using bruma::core::BluetoothNotice;
using bruma::core::DecideRemoval;
using bruma::core::DeviceStateText;
using bruma::core::IsPairedRow;
using bruma::core::KeepOnlyPaired;
using bruma::core::NoticeFor;
using bruma::core::NoticeText;
using bruma::core::PairFailure;
using bruma::core::PairFailureText;
using bruma::core::PairingPhase;
using bruma::core::PairingSession;
using bruma::core::RemovalOutcome;
using bruma::core::RemovalSentence;
using bruma::core::ShouldRetryPair;
using bruma::core::UnpairTargets;
using bruma::core::WithoutInquiry;
using bruma::core::WithoutPaired;

namespace {

BluetoothDeviceInfo Make(const wchar_t* id, const wchar_t* name, bool connected = false,
                         bool paired = true) {
    BluetoothDeviceInfo device;
    device.id = id;
    device.name = name;
    device.connected = connected;
    device.paired = paired;
    return device;
}

bool Same(const wchar_t* left, const wchar_t* right) { return wcscmp(left, right) == 0; }

std::wstring Names(const std::vector<BluetoothDeviceInfo>& devices) {
    std::wstring joined;
    for (const BluetoothDeviceInfo& device : devices) {
        if (!joined.empty()) joined += L",";
        joined += device.name;
    }
    return joined;
}

// --- Notice: which sentence the empty body shows -----------------------------

void NoticeFollowsTheAdapterState() {
    // No adapter is not "off": there is nothing the user could switch on, so the
    // sentence must not offer one.
    CHECK(NoticeFor(BluetoothAdapterState::Unavailable, 0) == BluetoothNotice::NoAdapter);
    CHECK(NoticeFor(BluetoothAdapterState::Unavailable, 3) == BluetoothNotice::NoAdapter);

    // An off radio keeps its rows out of the list even if the last scan left
    // some behind: a stale row would look paired and reachable.
    CHECK(NoticeFor(BluetoothAdapterState::Off, 0) == BluetoothNotice::AdapterOff);
    CHECK(NoticeFor(BluetoothAdapterState::Off, 4) == BluetoothNotice::AdapterOff);

    CHECK(NoticeFor(BluetoothAdapterState::On, 0) == BluetoothNotice::NoPairedDevices);
    CHECK(NoticeFor(BluetoothAdapterState::On, 1) == BluetoothNotice::None);
    CHECK(NoticeFor(BluetoothAdapterState::On, 9) == BluetoothNotice::None);
}

void EveryNoticeHasItsOwnSentence() {
    // Nothing to say must be silent, and no two states may share a sentence: the
    // same text for "off" and "no devices" is what makes a panel lie.
    CHECK(Same(NoticeText(BluetoothNotice::None), L""));
    CHECK(!Same(NoticeText(BluetoothNotice::NoAdapter), L""));
    CHECK(!Same(NoticeText(BluetoothNotice::AdapterOff), L""));
    CHECK(!Same(NoticeText(BluetoothNotice::NoPairedDevices), L""));

    CHECK(!Same(NoticeText(BluetoothNotice::NoAdapter), NoticeText(BluetoothNotice::AdapterOff)));
    CHECK(!Same(NoticeText(BluetoothNotice::NoAdapter),
                NoticeText(BluetoothNotice::NoPairedDevices)));
    CHECK(!Same(NoticeText(BluetoothNotice::AdapterOff),
                NoticeText(BluetoothNotice::NoPairedDevices)));
}

void DeviceStateTextFollowsTheLink() {
    // The row says what Windows says: a paired device with no link is not
    // connected, and a connected one keeps the accent dot in the paint.
    CHECK(Same(DeviceStateText(Make(L"id-1", L"Buds", true)), L"Connected"));
    CHECK(Same(DeviceStateText(Make(L"id-1", L"Buds", false)), L"Paired"));
}

void PairFailureTextIsSpecific() {
    CHECK(Same(PairFailureText(PairFailure::None), L""));
    CHECK(!Same(PairFailureText(PairFailure::Denied), L""));
    CHECK(!Same(PairFailureText(PairFailure::NotReady), L""));
    CHECK(!Same(PairFailureText(PairFailure::AlreadyPaired), L""));
    CHECK(!Same(PairFailureText(PairFailure::ConnectionFailed), L""));

    // Each reason tells the user something different to do; two reasons sharing
    // one sentence make the visible failure useless.
    CHECK(!Same(PairFailureText(PairFailure::Denied),
                PairFailureText(PairFailure::NotReady)));
    CHECK(!Same(PairFailureText(PairFailure::Denied),
                PairFailureText(PairFailure::ConnectionFailed)));
    CHECK(!Same(PairFailureText(PairFailure::NotReady),
                PairFailureText(PairFailure::ConnectionFailed)));
    CHECK(!Same(PairFailureText(PairFailure::AlreadyPaired),
                PairFailureText(PairFailure::ConnectionFailed)));
}

// --- PairingSession: the scan view's transitions -----------------------------

void BeginScanStartsClean() {
    PairingSession session;
    session.BeginScan();

    CHECK(session.phase == PairingPhase::Scanning);
    CHECK(session.failure == PairFailure::None);
    CHECK(session.discovered.empty());
    CHECK(session.pendingId.empty());
    CHECK(session.ScanOpen());
    CHECK(!session.Attempting());
}

void BeginScanClearsAPreviousFailure() {
    // Reopening the scan after "the device did not answer" must not keep showing
    // that reason over a fresh search.
    PairingSession session;
    session.BeginScan();
    session.ReplaceDiscovered({Make(L"id-1", L"Buds", false, false)});
    CHECK(session.BeginPair(L"id-1", L"Buds"));
    session.Fail(PairFailure::NotReady);
    CHECK(session.phase == PairingPhase::Failed);

    session.BeginScan();
    CHECK(session.phase == PairingPhase::Scanning);
    CHECK(session.failure == PairFailure::None);
    CHECK(session.discovered.empty());
    CHECK(session.pendingId.empty());
}

void ReplaceDiscoveredDropsVanishedAndOrders() {
    PairingSession session;
    session.BeginScan();

    session.ReplaceDiscovered(
        {Make(L"id-m", L"Mouse", false, false), Make(L"id-k", L"Keyboard", false, false)});
    CHECK(session.discovered.size() == 2);
    CHECK(Names(session.discovered) == L"Keyboard,Mouse");

    // A device that walked out of range leaves the list: the scan is the truth,
    // not the union of every scan that ever ran.
    session.ReplaceDiscovered({Make(L"id-k", L"Keyboard", false, false)});
    CHECK(session.discovered.size() == 1);
    CHECK(Names(session.discovered) == L"Keyboard");

    // Windows can report an unpaired id as linked or paired while a pairing
    // settles; a scan row is neither, because the pairing it would refer to does
    // not exist yet.
    session.ReplaceDiscovered({Make(L"id-a", L"Buds", true, true)});
    CHECK(session.discovered.size() == 1);
    CHECK(!session.discovered[0].connected);
    CHECK(!session.discovered[0].paired);

    // Duplicates collapse and the order is stable whatever order the scan came
    // in, which is what keeps rows from moving under the pointer.
    session.ReplaceDiscovered({Make(L"id-1", L"Bravo", false, false),
                               Make(L"id-2", L"apple", false, false),
                               Make(L"id-1", L"Bravo", false, false)});
    CHECK(session.discovered.size() == 2);
    CHECK(Names(session.discovered) == L"apple,Bravo");

    // An empty scan empties the list: the panel shows "No nearby devices yet"
    // instead of the last scan's rows.
    session.ReplaceDiscovered({});
    CHECK(session.discovered.empty());
}

void BeginPairNeedsAScanAndAnId() {
    PairingSession session;

    // Nothing is scanned yet: a click cannot start an attempt out of nothing.
    CHECK(!session.BeginPair(L"id-1", L"Buds"));
    CHECK(session.phase == PairingPhase::Idle);

    session.BeginScan();
    CHECK(!session.BeginPair(L"", L""));
    CHECK(session.phase == PairingPhase::Scanning);

    CHECK(session.BeginPair(L"id-1", L"Buds"));
    CHECK(session.phase == PairingPhase::Pairing);
    CHECK(session.pendingId == L"id-1");
    CHECK(session.pendingName == L"Buds");
    CHECK(session.Attempting());
    CHECK(session.ScanOpen());

    // One attempt at a time: a second click while it runs starts nothing and
    // does not replace the device the running attempt belongs to.
    CHECK(!session.BeginPair(L"id-2", L"Mouse"));
    CHECK(session.pendingId == L"id-1");
}

void SucceedReturnsToThePairedList() {
    PairingSession session;
    session.BeginScan();
    session.ReplaceDiscovered({Make(L"id-1", L"Buds", false, false)});
    CHECK(session.BeginPair(L"id-1", L"Buds"));

    session.Succeed();
    CHECK(session.phase == PairingPhase::Idle);
    CHECK(session.failure == PairFailure::None);
    CHECK(session.discovered.empty());
    CHECK(session.pendingId.empty());
    CHECK(!session.ScanOpen());
}

void FailKeepsTheDeviceAndTheListForARetry() {
    PairingSession session;
    session.BeginScan();
    session.ReplaceDiscovered({Make(L"id-1", L"Buds", false, false)});
    CHECK(session.BeginPair(L"id-1", L"Buds"));

    session.Fail(PairFailure::NotReady);
    CHECK(session.phase == PairingPhase::Failed);
    CHECK(session.failure == PairFailure::NotReady);
    // The row the user clicked is still there, with its name, so the retry is a
    // click and not a search.
    CHECK(session.pendingId == L"id-1");
    CHECK(session.pendingName == L"Buds");
    CHECK(session.discovered.size() == 1);
    CHECK(session.ScanOpen());
    CHECK(!session.Attempting());
}

void ALateResultCannotResurrectACancelledAttempt() {
    // Cancel is the user's decision. A result that arrives afterwards belongs to
    // an attempt nobody is waiting for: showing its failure over the paired list
    // would be a lie about a device the user already walked away from.
    PairingSession session;
    session.BeginScan();
    CHECK(session.BeginPair(L"id-1", L"Buds"));
    session.Cancel();
    CHECK(session.phase == PairingPhase::Idle);

    session.Fail(PairFailure::Denied);
    CHECK(session.phase == PairingPhase::Idle);
    CHECK(session.failure == PairFailure::None);

    session.Succeed();
    CHECK(session.phase == PairingPhase::Idle);
}

void ALateResultAfterSuccessChangesNothing() {
    PairingSession session;
    session.BeginScan();
    CHECK(session.BeginPair(L"id-1", L"Buds"));
    session.Succeed();

    session.Fail(PairFailure::ConnectionFailed);
    CHECK(session.phase == PairingPhase::Idle);
    CHECK(session.failure == PairFailure::None);

    // A second success for the attempt that already succeeded changes nothing.
    session.Succeed();
    CHECK(session.phase == PairingPhase::Idle);
}

void SuccessCannotOverwriteAShownFailure() {
    // The failure is what the user is reading. It stays until they retry or
    // leave; a stray success must not silently reopen the list.
    PairingSession session;
    session.BeginScan();
    session.ReplaceDiscovered({Make(L"id-1", L"Buds", false, false)});
    CHECK(session.BeginPair(L"id-1", L"Buds"));
    session.Fail(PairFailure::NotReady);

    session.Succeed();
    CHECK(session.phase == PairingPhase::Failed);
    CHECK(session.failure == PairFailure::NotReady);
}

void ACompletedAttemptWithNoFailureIsSuccess() {
    // The platform reports "finished" and "why" separately: a finished attempt
    // with no reason is a pairing that worked, never a failure with no text.
    PairingSession session;
    session.BeginScan();
    CHECK(session.BeginPair(L"id-1", L"Buds"));
    session.Fail(PairFailure::None);

    CHECK(session.phase == PairingPhase::Idle);
    CHECK(session.failure == PairFailure::None);
}

void RetryFromAFailureNeedsOnlyAClick() {
    // The device the user clicked is still on screen with its failure under the
    // title: retrying it is a click, not a cancel and a search.
    PairingSession session;
    session.BeginScan();
    session.ReplaceDiscovered({Make(L"id-1", L"Buds", false, false)});
    CHECK(session.BeginPair(L"id-1", L"Buds"));
    session.Fail(PairFailure::NotReady);

    CHECK(session.BeginPair(L"id-1", L"Buds"));
    CHECK(session.phase == PairingPhase::Pairing);
    CHECK(session.failure == PairFailure::None);
    CHECK(session.pendingId == L"id-1");
}

void CancelFromFailureReturnsToTheList() {
    PairingSession session;
    session.BeginScan();
    session.ReplaceDiscovered({Make(L"id-1", L"Buds", false, false)});
    CHECK(session.BeginPair(L"id-1", L"Buds"));
    session.Fail(PairFailure::Denied);

    session.Cancel();
    CHECK(session.phase == PairingPhase::Idle);
    CHECK(session.failure == PairFailure::None);
    CHECK(session.discovered.empty());
    CHECK(session.pendingName.empty());
}

void CancelOnThePairedListIsANoOp() {
    // Cancel is the scan view's only button; on the paired list there is nothing
    // to cancel, and a stray call must not wipe the list behind the user.
    PairingSession session;
    session.Cancel();

    CHECK(session.phase == PairingPhase::Idle);
    CHECK(session.failure == PairFailure::None);
    CHECK(session.discovered.empty());
    CHECK(!session.ScanOpen());
}

// --- PairFailure: a ceremony the panel cannot collect -----------------------
//
// The panel registers exactly one ceremony (confirm only). A device that wants a
// PIN gets RequiredHandlerNotRegistered, which is not a denial and not "keep it
// close": the sentence has to say that Windows Settings is the place to finish it,
// or the user retries a pairing that can never work from here.

void PinCeremonyIsItsOwnSentence() {
    CHECK(!Same(PairFailureText(PairFailure::NeedsPin), L""));
    CHECK(!Same(PairFailureText(PairFailure::NeedsPin), PairFailureText(PairFailure::Denied)));
    CHECK(!Same(PairFailureText(PairFailure::NeedsPin), PairFailureText(PairFailure::NotReady)));
    CHECK(
        !Same(PairFailureText(PairFailure::NeedsPin), PairFailureText(PairFailure::ConnectionFailed)));
    CHECK(
        !Same(PairFailureText(PairFailure::NeedsPin), PairFailureText(PairFailure::AlreadyPaired)));
}

// --- DecideRemoval / RemovalSentence ----------------------------------------
//
// "Remove device" answered AlreadyUnpaired for the controller, the panel said
// nothing because that status mapped to success, and the row stayed. Windows not
// complaining is not evidence the device is gone: the outcome is decided from the
// attempt *and* from what Windows still reports afterwards.

void RemovalNeedsWindowsToAgreeTheDeviceIsGone() {
    CHECK(DecideRemoval(false, false) == RemovalOutcome::Removed);
    CHECK(DecideRemoval(false, true) == RemovalOutcome::StillPaired);
    // A refusal is the more actionable thing to say: it is not "look again", it is
    // "Windows said no".
    CHECK(DecideRemoval(true, true) == RemovalOutcome::Refused);
    CHECK(DecideRemoval(true, false) == RemovalOutcome::Refused);
}

void RemovalSentenceSpeaksAboutTheDevice() {
    const std::wstring name = L"Xbox Wireless Controller";

    // A removal that worked leaves nothing to report.
    CHECK(RemovalSentence(RemovalOutcome::Removed, name).empty());

    CHECK(RemovalSentence(RemovalOutcome::Refused, name).find(name) != std::wstring::npos);
    CHECK(RemovalSentence(RemovalOutcome::StillPaired, name).find(name) != std::wstring::npos);
    CHECK(RemovalSentence(RemovalOutcome::Refused, name) !=
          RemovalSentence(RemovalOutcome::StillPaired, name));

    // A row without a name still gets a sentence that reads.
    CHECK(!RemovalSentence(RemovalOutcome::StillPaired, L"").empty());
    CHECK(!RemovalSentence(RemovalOutcome::Refused, L"").empty());
}

// --- ShouldRetryPair --------------------------------------------------------
//
// Windows answers NotReadyToPair for the first attempt on a device it has only
// just seen, and the second one works. A denial or a PIN request never improves by
// trying again, and three attempts is where the panel stops.

void PairRetriesAreBoundedToTransientFailures() {
    CHECK(ShouldRetryPair(1, true));
    CHECK(ShouldRetryPair(2, true));
    CHECK(ShouldRetryPair(3, true) == false);
    CHECK(ShouldRetryPair(4, true) == false);
    CHECK(ShouldRetryPair(1, false) == false);

    // An attempt that never ran is not a retry.
    CHECK(ShouldRetryPair(0, true) == false);
}

} // namespace

void RunBluetoothPanelTests() {
    NoticeFollowsTheAdapterState();
    EveryNoticeHasItsOwnSentence();
    DeviceStateTextFollowsTheLink();
    PairFailureTextIsSpecific();
    BeginScanStartsClean();
    BeginScanClearsAPreviousFailure();
    ReplaceDiscoveredDropsVanishedAndOrders();
    BeginPairNeedsAScanAndAnId();
    SucceedReturnsToThePairedList();
    FailKeepsTheDeviceAndTheListForARetry();
    ALateResultCannotResurrectACancelledAttempt();
    ALateResultAfterSuccessChangesNothing();
    SuccessCannotOverwriteAShownFailure();
    RetryFromAFailureNeedsOnlyAClick();
    ACompletedAttemptWithNoFailureIsSuccess();
    CancelFromFailureReturnsToTheList();
    CancelOnThePairedListIsANoOp();
    PinCeremonyIsItsOwnSentence();
    RemovalNeedsWindowsToAgreeTheDeviceIsGone();
    RemovalSentenceSpeaksAboutTheDevice();
    PairRetriesAreBoundedToTransientFailures();
}

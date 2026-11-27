#include "platform/bluetooth.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Devices.Bluetooth.Advertisement.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "core/bluetooth_refresh.h"
#include "core/log.h"

namespace bruma::platform {

namespace {

using winrt::Windows::Devices::Bluetooth::BluetoothConnectionStatus;
using winrt::Windows::Devices::Bluetooth::BluetoothDevice;
using winrt::Windows::Devices::Bluetooth::BluetoothLEDevice;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEAdvertisementReceivedEventArgs;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEAdvertisementWatcher;
using winrt::Windows::Devices::Bluetooth::Advertisement::BluetoothLEScanningMode;
using winrt::Windows::Devices::Enumeration::DeviceInformation;
using winrt::Windows::Devices::Enumeration::DeviceInformationUpdate;
using winrt::Windows::Devices::Enumeration::DevicePairingResultStatus;
using winrt::Windows::Devices::Enumeration::DeviceUnpairingResultStatus;
using winrt::Windows::Devices::Enumeration::DeviceWatcher;
using winrt::Windows::Devices::Radios::Radio;
using winrt::Windows::Devices::Radios::RadioAccessStatus;
using winrt::Windows::Devices::Radios::RadioKind;
using winrt::Windows::Devices::Radios::RadioState;
using winrt::Windows::Foundation::IInspectable;

// A burst while nobody drains the queue would grow without bound, and the ids
// only say "something moved": the list itself is re-read from Windows.
constexpr std::size_t kMaxQueuedIds = 64;

// When the paired list is re-read at all is core::ListRefresh's decision, with
// tests: an event reads at once, a radio that just came back is read on every
// poll until it settles, and a backstop rescan covers a watcher that stopped.

const wchar_t* AdapterText(core::BluetoothAdapterState state) {
    switch (state) {
    case core::BluetoothAdapterState::On:
        return L"on";
    case core::BluetoothAdapterState::Off:
        return L"off";
    case core::BluetoothAdapterState::Unavailable:
        break;
    }
    return L"unavailable";
}

// Windows files a device under the radio it speaks, and the two families have
// their own object and their own selector: BluetoothDevice only ever answers for
// classic (BR/EDR) devices, BluetoothLEDevice only for Bluetooth LE. An Xbox
// controller pairs as LE, so asking the classic API about it returns null while
// the pad is in the user's hands. The id prefix is what says which one to ask.
bool IsLowEnergyId(const std::wstring& id) {
    static constexpr wchar_t kPrefix[] = L"BluetoothLE#";
    return id.rfind(kPrefix, 0) == 0;
}

// Reads one enumeration result into plain data. Pairing is asked again because a
// device can be unpaired between the list and the read, and the connection
// status is the whole point of the read. True when that status was obtained: a
// device that vanished keeps the row it already had, disconnected.
bool ReadDevice(const DeviceInformation& info, core::BluetoothDeviceInfo* device) {
    device->id = info.Id().c_str();
    device->name = info.Name().c_str();
    device->paired = true;
    device->connected = false;

    // Windows answers false here for devices that are paired and in use (an Xbox
    // controller reports IsPaired false while it is connected), so the reading is
    // only half of what the panel shows; core combines it with the link state.
    bool reportedPaired = true;
    try {
        const auto pairing = info.Pairing();
        if (pairing) reportedPaired = pairing.IsPaired();
    } catch (const winrt::hresult_error&) {
    }

    // A fresh enumeration carries both AEP readings at no extra cost. Opening the
    // device to ask ConnectionStatus costs ~80 ms on this machine (measured with
    // `bt_probe cost`), which is most of the panel's one-second cadence and would
    // make the bar stutter; the handle is opened only when Windows did not report
    // the properties (a device outside the AEP schema may not have them).
    //
    // The pairing property is preferred over Pairing().IsPaired() because the two
    // disagree on this machine: the WinRT pairing object answered false for the
    // connected pad (the quirk core::IsPairedState exists for) while the stored AEP
    // pairing said true. Powering the pad off must not be read as unpairing it.
    bool aepConnected = false;
    bool haveAepConnected = false;
    bool aepPaired = false;
    bool haveAepPaired = false;
    try {
        const auto& properties = info.Properties();
        if (properties.HasKey(L"System.Devices.Aep.IsConnected")) {
            aepConnected = winrt::unbox_value_or<bool>(
                properties.Lookup(L"System.Devices.Aep.IsConnected"), false);
            haveAepConnected = true;
        }
        if (properties.HasKey(L"System.Devices.Aep.IsPaired")) {
            aepPaired = winrt::unbox_value_or<bool>(
                properties.Lookup(L"System.Devices.Aep.IsPaired"), false);
            haveAepPaired = true;
        }
    } catch (const winrt::hresult_error&) {
    }
    if (haveAepPaired) reportedPaired = aepPaired;

    try {
        if (haveAepConnected) {
            device->connected = aepConnected;
        } else if (IsLowEnergyId(device->id)) {
            const auto handle = BluetoothLEDevice::FromIdAsync(info.Id()).get();
            if (!handle) {
                device->paired = core::IsPairedState(reportedPaired, false);
                return false;
            }
            device->connected = handle.ConnectionStatus() == BluetoothConnectionStatus::Connected;
            // Asking for the status opens the device handle; it is closed right
            // away so the panel does not hold a link of its own.
            handle.Close();
        } else {
            const auto handle = BluetoothDevice::FromIdAsync(info.Id()).get();
            if (!handle) {
                device->paired = core::IsPairedState(reportedPaired, false);
                return false;
            }
            device->connected = handle.ConnectionStatus() == BluetoothConnectionStatus::Connected;
        }
    } catch (const winrt::hresult_error&) {
        device->paired = core::IsPairedState(reportedPaired, false);
        return false;
    }

    device->paired = core::IsPairedState(reportedPaired, device->connected);
    return true;
}

// Windows' verdict, translated once. The panel shows a sentence, never a status
// code, and "denied" (nothing the panel can retry) reads differently from "not
// ready" (keep the device close and try again).
core::PairFailure PairFailureOf(DevicePairingResultStatus status) {
    switch (status) {
    case DevicePairingResultStatus::Paired:
        return core::PairFailure::None;
    case DevicePairingResultStatus::AlreadyPaired:
        return core::PairFailure::AlreadyPaired;

    // The ceremony we could not complete. The panel registers confirm-only, so a
    // device that wants a PIN or a code gets this instead of a failure it could
    // retry forever: Windows Settings is the only place that can finish it.
    case DevicePairingResultStatus::RequiredHandlerNotRegistered:
        return core::PairFailure::NeedsPin;

    // The user's answer, a policy or a radio switch: the panel can only report
    // it, a second click changes nothing.
    case DevicePairingResultStatus::AccessDenied:
    case DevicePairingResultStatus::AuthenticationNotAllowed:
    case DevicePairingResultStatus::AuthenticationFailure:
    case DevicePairingResultStatus::PairingCanceled:
    case DevicePairingResultStatus::RejectedByHandler:
    case DevicePairingResultStatus::ProtectionLevelCouldNotBeMet:
        return core::PairFailure::Denied;

    // The device stopped answering or never was available: keep it close and
    // try again is exactly the advice that works.
    case DevicePairingResultStatus::NotReadyToPair:
    case DevicePairingResultStatus::NotPaired:
    case DevicePairingResultStatus::AuthenticationTimeout:
    case DevicePairingResultStatus::ConnectionRejected:
    case DevicePairingResultStatus::TooManyConnections:
        return core::PairFailure::NotReady;

    default:
        break;
    }
    return core::PairFailure::ConnectionFailed;
}

// A refusal that a second attempt can turn into a pairing, and the reason
// core::ShouldRetryPair exists: Windows answers NotReadyToPair for the first
// attempt on a device it has only just seen.
bool IsTransientPairStatus(DevicePairingResultStatus status) {
    switch (status) {
    case DevicePairingResultStatus::NotReadyToPair:
    case DevicePairingResultStatus::ConnectionRejected:
    case DevicePairingResultStatus::OperationAlreadyInProgress:
    case DevicePairingResultStatus::RemoteDeviceHasAssociation:
        return true;
    default:
        return false;
    }
}

const wchar_t* PairStatusText(DevicePairingResultStatus status) {
    switch (status) {
    case DevicePairingResultStatus::Paired:
        return L"paired";
    case DevicePairingResultStatus::NotReadyToPair:
        return L"not ready to pair";
    case DevicePairingResultStatus::NotPaired:
        return L"not paired";
    case DevicePairingResultStatus::AlreadyPaired:
        return L"already paired";
    case DevicePairingResultStatus::ConnectionRejected:
        return L"connection rejected";
    case DevicePairingResultStatus::TooManyConnections:
        return L"too many connections";
    case DevicePairingResultStatus::HardwareFailure:
        return L"hardware failure";
    case DevicePairingResultStatus::AuthenticationTimeout:
        return L"authentication timeout";
    case DevicePairingResultStatus::AuthenticationNotAllowed:
        return L"authentication not allowed";
    case DevicePairingResultStatus::AuthenticationFailure:
        return L"authentication failure";
    case DevicePairingResultStatus::NoSupportedProfiles:
        return L"no supported profiles";
    case DevicePairingResultStatus::ProtectionLevelCouldNotBeMet:
        return L"protection level could not be met";
    case DevicePairingResultStatus::AccessDenied:
        return L"access denied";
    case DevicePairingResultStatus::InvalidCeremonyData:
        return L"invalid ceremony data";
    case DevicePairingResultStatus::PairingCanceled:
        return L"pairing canceled";
    case DevicePairingResultStatus::OperationAlreadyInProgress:
        return L"operation already in progress";
    case DevicePairingResultStatus::RequiredHandlerNotRegistered:
        return L"required handler not registered";
    case DevicePairingResultStatus::RejectedByHandler:
        return L"rejected by handler";
    case DevicePairingResultStatus::RemoteDeviceHasAssociation:
        return L"remote device has association";
    case DevicePairingResultStatus::Failed:
        break;
    }
    return L"failed";
}

const wchar_t* UnpairStatusText(DeviceUnpairingResultStatus status) {
    switch (status) {
    case DeviceUnpairingResultStatus::Unpaired:
        return L"unpaired";
    case DeviceUnpairingResultStatus::AlreadyUnpaired:
        return L"already unpaired";
    case DeviceUnpairingResultStatus::OperationAlreadyInProgress:
        return L"operation already in progress";
    case DeviceUnpairingResultStatus::AccessDenied:
        return L"access denied";
    case DeviceUnpairingResultStatus::Failed:
        break;
    }
    return L"failed";
}

// Windows files a device under the radio it speaks, and a selector only ever
// answers for its own family: the classic (BR/EDR) selector never returns a LE
// device, so one selector is not enough. An Xbox controller pairs as LE, and with
// only the classic selector it does not exist for the panel at all.
using Selectors = std::array<winrt::hstring, 2>;

Selectors PairedSelectors() {
    return Selectors{BluetoothDevice::GetDeviceSelectorFromPairingState(true),
                     BluetoothLEDevice::GetDeviceSelectorFromPairingState(true)};
}

// The properties a read carries, and that the watcher must be told to follow: a watcher only
// reports an Update for a property it was asked for, and without these a controller that
// powers off or reconnects raises no event at all.
winrt::Windows::Foundation::Collections::IVector<winrt::hstring> LinkProperties() {
    return winrt::single_threaded_vector<winrt::hstring>(
        {L"System.Devices.Aep.IsConnected", L"System.Devices.Aep.IsPaired"});
}

Selectors NearbySelectors() {
    return Selectors{BluetoothDevice::GetDeviceSelectorFromPairingState(false),
                     BluetoothLEDevice::GetDeviceSelectorFromPairingState(false)};
}

// One watcher per family, for the same reason. A watcher only reports changes for
// the protocol it was created for, so a pad switched on would otherwise sit in
// the panel until the periodic rescan picked it up.
struct DeviceWatch {
    DeviceWatcher watcher{nullptr};
    winrt::event_token addedToken{};
    winrt::event_token updatedToken{};
    winrt::event_token removedToken{};
    winrt::event_token completedToken{};
    winrt::event_token stoppedToken{};
};

void StopWatch(DeviceWatch& watch) {
    if (!watch.watcher) return;

    try {
        watch.watcher.Stop();
    } catch (const winrt::hresult_error&) {
        // Already stopped; the handlers come off either way.
    }

    try {
        if (watch.addedToken.value != 0) watch.watcher.Added(watch.addedToken);
        if (watch.updatedToken.value != 0) watch.watcher.Updated(watch.updatedToken);
        if (watch.removedToken.value != 0) watch.watcher.Removed(watch.removedToken);
        if (watch.completedToken.value != 0) {
            watch.watcher.EnumerationCompleted(watch.completedToken);
        }
        if (watch.stoppedToken.value != 0) watch.watcher.Stopped(watch.stoppedToken);
    } catch (const winrt::hresult_error&) {
    }

    watch = {};
}

// One read of the paired lists, both families, into plain data. Called from the
// UI thread (Poll) and from the removal worker, which is why it is a free
// function and why the caller brings the apartment.
//
// `readableLists` counts the selectors that answered, and `unreadableId` is the
// first device whose connection status could not be read: zero readable lists
// means Windows told us nothing, and an empty result is not a list.
std::vector<core::BluetoothDeviceInfo> EnumeratePaired(unsigned* readableLists,
                                                      std::wstring* unreadableId) {
    std::vector<core::BluetoothDeviceInfo> devices;

    // The link state of every row comes from the enumeration itself when Windows
    // has it: this property is what keeps a one-second read at milliseconds
    // instead of one device handle per row.
    const auto properties = LinkProperties();

    try {
        for (const winrt::hstring& selector : PairedSelectors()) {
            try {
                for (const auto& info : DeviceInformation::FindAllAsync(selector, properties).get()) {
                    core::BluetoothDeviceInfo device;
                    if (!ReadDevice(info, &device) && unreadableId->empty()) {
                        *unreadableId = device.id;
                    }
                    devices.push_back(std::move(device));
                }
                ++*readableLists;
            } catch (const winrt::hresult_error&) {
                // One family failing is not both; what the other one reported is
                // still true. RefreshDevices logs it once.
            }
        }
    } catch (const winrt::hresult_error&) {
    }

    return devices;
}

// True when Windows still lists this device as paired right now. The removal
// path asks this instead of trusting the unpairing status: AlreadyUnpaired for a
// device Windows still shows is exactly the answer that made removal look broken.
bool StillPaired(const std::wstring& id) {
    unsigned readableLists = 0;
    std::wstring unreadableId;
    std::vector<core::BluetoothDeviceInfo> devices = EnumeratePaired(&readableLists, &unreadableId);

    // Windows did not answer: claiming the device is gone would be a guess.
    if (readableLists == 0) return true;

    // The selector is not a paired filter (it also returns cached devices), so the
    // rows are the evidence, not the query that produced them.
    core::KeepOnlyPaired(devices);
    return core::ContainsDevice(devices, id);
}

// Turns one nearby enumeration result into a scan row. False when the panel must
// not offer it.
bool ReadNearbyRow(const DeviceInformation& info, core::BluetoothDeviceInfo* device) {
    device->id = info.Id().c_str();
    device->name = info.Name().c_str();

    // A row here means "in range, not paired": the panel must not claim a link for
    // a pairing that does not exist.
    device->paired = false;
    device->connected = false;
    if (!core::IsPairCandidate(*device)) return false;

    // Windows' LE selector returns devices it merely knows (IssueInquiry false),
    // and one of those can be paired already, so its own answer is checked too.
    try {
        const auto pairing = info.Pairing();
        if (pairing && pairing.IsPaired()) return false;
    } catch (const winrt::hresult_error&) {
    }

    return true;
}

// One nearby selector, read into scan rows. `failure` receives the first error
// code: a family that refuses is not the same as a family that found nothing.
std::vector<core::BluetoothDeviceInfo> EnumerateNearby(const winrt::hstring& selector,
                                                      unsigned* readableLists,
                                                      unsigned* failure) {
    std::vector<core::BluetoothDeviceInfo> rows;

    try {
        for (const auto& info : DeviceInformation::FindAllAsync(selector).get()) {
            core::BluetoothDeviceInfo device;
            if (ReadNearbyRow(info, &device)) rows.push_back(std::move(device));
        }
        ++*readableLists;
    } catch (const winrt::hresult_error& error) {
        if (*failure == 0) *failure = static_cast<unsigned>(error.code());
    }

    return rows;
}

// The nearby query for one family. With `inquiry` the selector is Windows' own,
// and it costs a thirty-second inquiry per radio (measured: 30.013 s classic,
// 30.015 s LE). Without it the same question is answered from the cache in
// milliseconds (core::WithoutInquiry), which is the list the user already saw a
// notification about.
winrt::hstring NearbySelector(std::size_t family, bool inquiry) {
    const Selectors selectors = NearbySelectors();
    if (inquiry) return selectors[family];
    return winrt::hstring(core::WithoutInquiry(selectors[family].c_str()));
}

// Pairs one device through the custom pairing object.
//
// The parameterless PairAsync() registers no ceremony, so every device that asks
// the user to confirm — which is what a controller in pairing mode does — answers
// RequiredHandlerNotRegistered. Registering confirm-only and accepting the request
// is what makes a pairing succeed at all; a ceremony the panel cannot collect (a
// PIN, a code on screen) is left unregistered on purpose and reported as such.
core::PairFailure PairBluetoothDevice(const std::wstring& id) {
    const auto info = DeviceInformation::CreateFromIdAsync(id).get();
    auto pairing = info.Pairing();
    auto custom = pairing.Custom();

    std::atomic<bool> answered{false};
    const winrt::event_token token = custom.PairingRequested(
        [&answered](const winrt::Windows::Devices::Enumeration::DeviceInformationCustomPairing&,
                    const winrt::Windows::Devices::Enumeration::DevicePairingRequestedEventArgs&
                        args) {
            if (args.PairingKind() != winrt::Windows::Devices::Enumeration::DevicePairingKinds::
                                          ConfirmOnly) {
                return;
            }
            args.Accept();
            answered.store(true);
        });

    DevicePairingResultStatus status = DevicePairingResultStatus::Failed;
    unsigned attempts = 0;
    for (;;) {
        ++attempts;
        try {
            status = custom
                         .PairAsync(winrt::Windows::Devices::Enumeration::DevicePairingKinds::
                                        ConfirmOnly)
                         .get()
                         .Status();
        } catch (const winrt::hresult_error& error) {
            core::Log(L"bluetooth: pairing call failed (0x%08X)",
                      static_cast<unsigned>(error.code()));
            custom.PairingRequested(token);
            return core::PairFailure::ConnectionFailed;
        }

        core::Log(L"bluetooth: pairing attempt %u -> status %d (%s), confirmed=%s", attempts,
                  static_cast<int>(status), PairStatusText(status),
                  answered.load() ? L"yes" : L"no");

        if (status == DevicePairingResultStatus::Paired) break;
        if (!core::ShouldRetryPair(attempts, IsTransientPairStatus(status))) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
    }

    custom.PairingRequested(token);
    return PairFailureOf(status);
}

// Removes one device: every endpoint it has, then Windows' own answer.
//
// Unpairing the id on screen is not enough. A dual-mode device is two endpoints,
// Windows keeps the pairing on either, and the one that is not the pairing answers
// AlreadyUnpaired — which is why a single attempt logged "succeeded" and removed
// nothing. After the attempts, the paired list is read again: a device that is
// still there is a removal that did not happen, whatever the statuses said.
core::RemovalOutcome RemoveBluetoothDevice(const std::wstring& id,
                                  const std::vector<core::BluetoothDeviceInfo>& known) {
    const std::vector<std::wstring> targets = core::UnpairTargets(id, known);
    bool refused = false;

    for (const std::wstring& target : targets) {
        try {
            const auto info = DeviceInformation::CreateFromIdAsync(target).get();
            const DeviceUnpairingResultStatus status = info.Pairing().UnpairAsync().get().Status();
            core::Log(L"bluetooth: unpair %s -> %s (%d)", target.c_str(), UnpairStatusText(status),
                      static_cast<int>(status));

            if (status == DeviceUnpairingResultStatus::Unpaired) break;
            if (status == DeviceUnpairingResultStatus::AccessDenied) {
                refused = true;
                break;
            }
            // AlreadyUnpaired here means this endpoint does not hold the pairing:
            // the next one is asked.
        } catch (const winrt::hresult_error& error) {
            core::Log(L"bluetooth: unpair %s failed (0x%08X)", target.c_str(),
                      static_cast<unsigned>(error.code()));
        }
    }

    const bool stillPaired = StillPaired(id);
    core::Log(L"bluetooth: removal asked %zu endpoint(s); still paired: %s", targets.size(),
              stillPaired ? L"yes" : L"no");
    return core::DecideRemoval(refused, stillPaired);
}

} // namespace

// One attempt's state, shared with the worker thread instead of owned by it: a
// detached thread must be able to finish after the bar is gone.
struct OpSignal {
    std::mutex mutex;
    DeviceOperationStatus status;
    // Bumped by Shutdown and by every new attempt, so a late result is ignored
    // instead of overwriting a newer one.
    unsigned generation = 0;
    std::atomic<bool> changed{false};
};

// One scan's state, shared with its worker for the same reason the operation
// slot is: a detached inquiry must be able to finish after the bar is gone. The
// result is written under the mutex and folded into the panel's list by Poll(),
// so only the UI thread ever reads the list the panel draws.
struct ScanSignal {
    std::mutex mutex;
    std::vector<core::BluetoothDeviceInfo> result;
    // True when `result` is an answer nobody has folded in yet. A scan answers
    // many times — the cached list first, then every device the inquiry hears —
    // so this is a "new answer" flag, not a "the scan is over" one.
    bool published = false;           // guarded by mutex
    bool loggedFailure = false;       // guarded by mutex
    unsigned generation = 0;          // guarded by mutex
    std::atomic<bool> running{false};
};

namespace {

// One scan's working set, alive as long as any of its threads or event handlers
// can still reach it: the bar can close in the middle of an inquiry, and a
// callback that lands afterwards must find memory that still exists. Shared
// ownership is what makes that safe.
struct ScanGather {
    std::shared_ptr<ScanSignal> signal;
    // The paired list at the moment the scan started: the worker must never read
    // state the UI thread rewrites.
    std::vector<core::BluetoothDeviceInfo> paired;
    unsigned generation = 0;

    std::mutex publishMutex;  // one publisher at a time
    std::mutex rowsMutex;     // guards `rows`
    std::vector<core::BluetoothDeviceInfo> rows;

    // Addresses a BLE advertisement reported, and the ones already turned into a
    // row. The callback only queues; resolving an address is a WinRT call and
    // belongs to the scan's own thread, not to an SDK event thread.
    std::mutex adsMutex;
    std::vector<unsigned long long> advertised;
    std::vector<unsigned long long> resolved;

    std::atomic<int> completed{0};      // watchers that finished enumerating
    std::atomic<unsigned> readable{0};  // watchers that started
    std::atomic<unsigned> failure{0};
};

// Publishes one answer for a scan: drops what the paired list already shows,
// normalizes, and hands it to the UI thread through the signal. Safe to call from
// the scan's own thread or from a watcher callback. False when this scan was
// abandoned (the radio went off, or the bar closed).
bool PublishScan(ScanGather& scan, std::vector<core::BluetoothDeviceInfo> rows) {
    std::lock_guard<std::mutex> publish(scan.publishMutex);

    rows = core::WithoutPaired(std::move(rows), scan.paired);
    core::NormalizeDevices(rows);

    std::lock_guard<std::mutex> lock(scan.signal->mutex);
    if (scan.signal->generation != scan.generation) return false;
    scan.signal->result = std::move(rows);
    scan.signal->published = true;
    return true;
}

bool ScanAbandoned(ScanGather& scan) {
    std::lock_guard<std::mutex> lock(scan.signal->mutex);
    return scan.signal->generation != scan.generation;
}

// Adds or replaces one row by physical-device identity, so a device heard twice
// (both radios, a repeat advertisement, a watcher report) stays one row. The caller
// holds rowsMutex and publishes.
void UpsertRow(ScanGather& scan, core::BluetoothDeviceInfo device) {
    const std::wstring key = core::DeviceKeyFromId(device.id);
    const auto same = std::find_if(scan.rows.begin(), scan.rows.end(),
                                   [&key](const core::BluetoothDeviceInfo& row) {
                                       return core::DeviceKeyFromId(row.id) == key;
                                   });
    if (same != scan.rows.end()) {
        *same = std::move(device);
        return;
    }
    scan.rows.push_back(std::move(device));
}

// One device as a watcher reported it, published on its own: the row is on screen
// while the inquiry is still running.
void AddNearbyRow(ScanGather& scan, const DeviceInformation& info) {
    core::BluetoothDeviceInfo device;
    try {
        if (!ReadNearbyRow(info, &device)) return;
    } catch (const winrt::hresult_error&) {
        // A watcher callback must never throw: there is no handler above it.
        return;
    }

    std::vector<core::BluetoothDeviceInfo> snapshot;
    {
        std::lock_guard<std::mutex> lock(scan.rowsMutex);
        UpsertRow(scan, std::move(device));
        snapshot = scan.rows;
    }
    PublishScan(scan, std::move(snapshot));
}

// The nearby watcher: same shape as DeviceWatch, minus the events a scan does not
// use. Removed is ignored on purpose — one scan is one look at the air, and the
// next scan replaces the list.
struct NearbyWatch {
    DeviceWatcher watcher{nullptr};
    winrt::event_token addedToken{};
    winrt::event_token completedToken{};
    winrt::event_token stoppedToken{};
};

// Turns one advertised address into a scan row.
//
// This is the fast path and the reason the panel no longer waits thirty seconds.
// Measured on this machine: the AEP inquiry reports a device only when its window
// closes (30.016 s), while the controller's advertisement arrives 165–280 ms after
// the scan starts, and resolving it with FromBluetoothAddressAsync costs 39 ms and
// gives the same association-endpoint id the inquiry would have produced.
//
// True when the address was understood — including "already paired", which is not
// a row but must not be retried. False means the resolve failed and the next
// advertisement may try again.
bool ReadAdvertisedDevice(unsigned long long address, core::BluetoothDeviceInfo* device) {
    try {
        const auto handle = BluetoothLEDevice::FromBluetoothAddressAsync(address).get();
        if (!handle) return false;

        core::BluetoothDeviceInfo row;
        row.id = handle.DeviceId().c_str();
        row.name = handle.Name().c_str();
        row.paired = false;
        row.connected = false;

        // The handle is closed right away: the panel must not hold a link of its
        // own to a device it is only offering.
        handle.Close();

        // A paired or already-linked device is not on offer. WithoutPaired drops it
        // as well, but not resolving it again is what keeps the scan quiet.
        if (core::IsPairCandidate(row)) *device = std::move(row);
        return true;
    } catch (const winrt::hresult_error&) {
        return false;
    }
}

// Resolves the addresses the advertisement watcher queued and folds them into the
// scan's rows. Runs on the scan's thread, never inside an event callback.
void DrainAdvertisements(ScanGather& scan) {
    std::vector<unsigned long long> batch;
    {
        std::lock_guard<std::mutex> lock(scan.adsMutex);
        batch.swap(scan.advertised);
    }
    if (batch.empty()) return;

    std::vector<core::BluetoothDeviceInfo> found;
    for (const unsigned long long address : batch) {
        core::BluetoothDeviceInfo device;
        const bool understood = ReadAdvertisedDevice(address, &device);
        if (!understood) continue;  // the next advertisement of it may try again

        {
            std::lock_guard<std::mutex> lock(scan.adsMutex);
            scan.resolved.push_back(address);
        }
        // No id means "already paired or linked": understood, and not a row.
        if (!device.id.empty()) found.push_back(std::move(device));
    }
    if (found.empty()) return;

    std::vector<core::BluetoothDeviceInfo> snapshot;
    {
        std::lock_guard<std::mutex> lock(scan.rowsMutex);
        for (core::BluetoothDeviceInfo& row : found) UpsertRow(scan, std::move(row));
        snapshot = scan.rows;
    }

    // One publish per batch: NormalizeDevices collapses a device heard on both
    // radios or twice over, which is what keeps one advertisement one row.
    PublishScan(scan, std::move(snapshot));
}

void StopNearbyWatch(NearbyWatch& watch) {
    if (!watch.watcher) return;

    // Handlers come off before the apartment goes away: a callback that outlives
    // this thread's apartment is a crash waiting for a busy radio.
    try {
        if (watch.addedToken.value != 0) watch.watcher.Added(watch.addedToken);
        if (watch.completedToken.value != 0) {
            watch.watcher.EnumerationCompleted(watch.completedToken);
        }
        if (watch.stoppedToken.value != 0) watch.watcher.Stopped(watch.stoppedToken);
    } catch (const winrt::hresult_error&) {
    }

    try {
        watch.watcher.Stop();
    } catch (const winrt::hresult_error&) {
    }

    watch = {};
}

// How long a scan listens. The Bluetooth spec bounds an inquiry at about thirty
// seconds and Windows reports the end of it, so this is the backstop for a watcher
// that never finishes — not the expected path.
constexpr auto kScanWindow = std::chrono::seconds(40);

} // namespace

struct Bluetooth::Impl {
    // Cached like the Wi-Fi radio: Windows owns the device, the handle only makes
    // a poll a property read instead of an enumeration.
    Radio radio{nullptr};

    // One per Bluetooth family, classic and LE.
    std::array<DeviceWatch, 2> watches;

    // The watcher runs on an SDK thread: it appends an id and sets dirty under
    // this mutex, and the UI thread drains both from Poll().
    std::mutex queueMutex;
    std::vector<std::wstring> queuedIds;
    std::atomic<bool> dirty{false};

    // False once Shutdown starts, so a late callback cannot touch the queue.
    std::atomic<bool> accepting{true};

    // When the paired list is re-read: an event at once, every poll while a radio
    // that just came back settles, and a backstop rescan otherwise.
    core::ListRefresh refresh;

    // The panel's own cadence while it is on screen: one read per second,
    // because a device powering off reports nothing to the watcher.
    core::VisibleRefresh panelRefresh;

    bool loggedRefreshFailure = false;
    bool loggedDeviceFailure = false;
    bool loggedScanFailure = false;

    // The one attempt slot. Its state lives in a shared block so the worker can
    // outlive this object without touching it.
    std::shared_ptr<OpSignal> operation = std::make_shared<OpSignal>();
    std::thread worker;

    // The one scan slot, same shape: a Bluetooth inquiry takes half a minute and
    // must not hold the bar's message loop while it waits.
    std::shared_ptr<ScanSignal> scan = std::make_shared<ScanSignal>();
    std::thread scanWorker;
};

Bluetooth::Bluetooth() : impl_(std::make_unique<Impl>()) {}
Bluetooth::~Bluetooth() = default;

bool Bluetooth::Init() {
    ResolveRadio();
    // Not NoteAdapter: this is the first reading, the list is read right here,
    // and StartWatcher below is the one that starts the watchers the settle exists
    // to restart.
    adapter_ = CurrentState();
    RefreshDevices();
    StartWatcher();

    core::Log(L"bluetooth: adapter %s, %zu paired device(s)", AdapterText(adapter_),
              devices_.size());
    const bool watching = impl_->watches[0].watcher || impl_->watches[1].watcher;
    return impl_->radio || watching;
}

void Bluetooth::Shutdown() {
    // No callback may queue anything while the watcher is being torn down.
    impl_->accepting.store(false);
    StopWatcher();
    impl_->radio = nullptr;

    {
        std::lock_guard<std::mutex> lock(impl_->queueMutex);
        impl_->queuedIds.clear();
    }
    impl_->dirty.store(false);

    // A worker may still be waiting on Windows. It owns a shared copy of the
    // attempt state and touches nothing else, so it is detached and its result
    // is invalidated by the generation bump.
    {
        std::lock_guard<std::mutex> lock(impl_->operation->mutex);
        ++impl_->operation->generation;
        impl_->operation->status = {};
    }
    if (impl_->worker.joinable()) impl_->worker.detach();

    // Same for an inquiry Windows is still running: it may take half a minute
    // more, and its answer is no longer anyone's.
    {
        std::lock_guard<std::mutex> lock(impl_->scan->mutex);
        ++impl_->scan->generation;
        impl_->scan->result.clear();
        impl_->scan->published = false;
    }
    if (impl_->scanWorker.joinable()) impl_->scanWorker.detach();

    devices_.clear();
    discovered_.clear();
    adapter_ = core::BluetoothAdapterState::Unavailable;
}

void Bluetooth::ResolveRadio() {
    if (impl_->radio) return;

    try {
        const auto radios = Radio::GetRadiosAsync().get();
        for (const auto& radio : radios) {
            if (radio.Kind() != RadioKind::Bluetooth) continue;
            impl_->radio = radio;
            break;
        }
    } catch (const winrt::hresult_error& error) {
        core::Log(L"bluetooth: radio enumeration failed (0x%08X)",
                  static_cast<unsigned>(error.code()));
        return;
    }

    // Looked up once: an adapter is a system device, and re-enumerating from
    // every poll would cost more than the state it reads.
    if (!impl_->radio) core::Log(L"bluetooth: no Bluetooth radio found");
}

core::BluetoothAdapterState Bluetooth::CurrentState() {
    if (!impl_->radio) return core::BluetoothAdapterState::Unavailable;

    // Disabled is the radio switched off by policy or by the user's own switch,
    // which is the same thing the panel shows.
    try {
        return impl_->radio.State() == RadioState::On ? core::BluetoothAdapterState::On
                                                      : core::BluetoothAdapterState::Off;
    } catch (const winrt::hresult_error&) {
        // The handle outlives a hiccup: keeping it lets the next poll recover
        // instead of enumerating again.
        return core::BluetoothAdapterState::Unavailable;
    }
}

bool Bluetooth::RefreshNow() { return RefreshDevices(); }

bool Bluetooth::RefreshDevices() {
    unsigned readableLists = 0;
    std::wstring unreadableId;
    std::vector<core::BluetoothDeviceInfo> next = EnumeratePaired(&readableLists, &unreadableId);

    if (!unreadableId.empty() && !impl_->loggedDeviceFailure) {
        impl_->loggedDeviceFailure = true;
        core::Log(L"bluetooth: connection state of %s unavailable", unreadableId.c_str());
    }
    if (readableLists == 0 && !impl_->loggedRefreshFailure) {
        impl_->loggedRefreshFailure = true;
        core::Log(L"bluetooth: paired device read failed");
    }

    // A list that could not be read is not a list: an empty one is what the panel
    // can render without lying. One family failing is not both, and what the other
    // family reported is still true.
    if (readableLists == 0) {
        const bool hadDevices = !devices_.empty();
        devices_.clear();
        return hadDevices;
    }

    // Windows promises no order and can repeat a device across the two families;
    // core decides both, and the same rules are covered by tests.
    core::NormalizeDevices(next);

    // The selector is not a paired filter: `GetDeviceSelectorFromPairingState(true)`
    // expands to "(IsPaired:=True OR IssueInquiry:=False)", so it also answers with
    // every device Windows merely has cached. Keeping those rows is what made a
    // removed device reappear and a scan offer something already paired.
    core::KeepOnlyPaired(next);

    if (core::SameDevices(devices_, next)) return false;

    devices_ = std::move(next);
    return true;
}

void Bluetooth::StartWatcher() {
    Selectors selectors;
    try {
        selectors = PairedSelectors();
    } catch (const winrt::hresult_error& error) {
        core::Log(L"bluetooth: device watcher failed (0x%08X); changes wait for the rescan",
                  static_cast<unsigned>(error.code()));
        return;
    }

    for (std::size_t i = 0; i < selectors.size(); ++i) {
        DeviceWatch& watch = impl_->watches[i];
        try {
            watch.watcher = DeviceInformation::CreateWatcher(selectors[i], LinkProperties());

            // Everything the callbacks do is queue an id: the SDK's thread has no
            // business reading the list, and no COM call is made from it.
            watch.addedToken = watch.watcher.Added(
                [this](const DeviceWatcher&, const DeviceInformation& info) {
                    NoteChange(info.Id().c_str());
                });
            watch.updatedToken = watch.watcher.Updated(
                [this](const DeviceWatcher&, const DeviceInformationUpdate& update) {
                    NoteChange(update.Id().c_str());
                });
            watch.removedToken = watch.watcher.Removed(
                [this](const DeviceWatcher&, const DeviceInformationUpdate& update) {
                    NoteChange(update.Id().c_str());
                });
            watch.completedToken = watch.watcher.EnumerationCompleted(
                [this](const DeviceWatcher&, const IInspectable&) { NoteChange(nullptr); });
            watch.stoppedToken = watch.watcher.Stopped(
                [this](const DeviceWatcher&, const IInspectable&) { NoteChange(nullptr); });

            watch.watcher.Start();
        } catch (const winrt::hresult_error& error) {
            core::Log(L"bluetooth: device watcher failed (0x%08X); changes wait for the rescan",
                      static_cast<unsigned>(error.code()));
            StopWatch(watch);
        }
    }
}

void Bluetooth::StopWatcher() {
    for (DeviceWatch& watch : impl_->watches) StopWatch(watch);
}

void Bluetooth::RestartWatcher() {
    // The watcher does not survive the radio: Windows answers Stopped when the
    // adapter goes off (measured: "watcher stopped" one poll after the switch),
    // and a watcher that stopped reports nothing ever again. Without this every
    // change after a radio cycle waited for the periodic rescan.
    StopWatcher();
    StartWatcher();
}

// One place applies an adapter reading, because two different moments need the
// same consequence: the panel's own switch (SetAdapterOn reads back at once) and
// a radio moved from Windows, policy or the keyboard (Poll sees it later).
bool Bluetooth::NoteAdapter(core::BluetoothAdapterState now) {
    if (now == adapter_) return false;

    const core::BluetoothAdapterState before = adapter_;
    adapter_ = now;

    if (before != core::BluetoothAdapterState::On &&
        now == core::BluetoothAdapterState::On) {
        // The radio came back. Its watchers stopped with it, and the pairings it
        // reconnects are enumerated again a moment later: measured here, a read
        // taken right after the switch found nothing and the row was back 750 ms
        // later. Read on every poll until it settles instead of once, and listen
        // again so later changes are pushed.
        impl_->refresh.RadioTurnedOn();
        RestartWatcher();
        core::Log(L"bluetooth: adapter on again; watchers restarted, reading until the list settles");
    }
    return true;
}

void Bluetooth::NoteChange(const wchar_t* id) {
    if (!impl_->accepting.load(std::memory_order_relaxed)) return;

    impl_->dirty.store(true, std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(impl_->queueMutex);
    if (!id || impl_->queuedIds.size() >= kMaxQueuedIds) return;
    impl_->queuedIds.emplace_back(id);
}

bool Bluetooth::Poll(bool panelVisible) {
    // Reclaim a worker that finished since the last poll. Joining is instant once
    // the attempt reached a terminal state, and it never blocks on Windows.
    {
        bool finished = false;
        {
            std::lock_guard<std::mutex> lock(impl_->operation->mutex);
            finished = impl_->operation->status.state != OperationState::Running;
        }
        if (finished && impl_->worker.joinable()) impl_->worker.join();
    }

    // A finished attempt is a reason to re-read the list: pairing adds a row,
    // un-pairing removes one.
    const bool operationChanged = impl_->operation->changed.exchange(false);

    bool queued = false;
    {
        std::lock_guard<std::mutex> lock(impl_->queueMutex);
        queued = !impl_->queuedIds.empty();
        impl_->queuedIds.clear();
    }

    // News — a watcher report, a finished attempt, a state change we made — is
    // read at once. With no news the policy decides: every poll while a radio that
    // just came back settles, and a backstop rescan otherwise. A visible panel is
    // the exception: it reads on its own cadence, because the change it cares
    // about (a device powering off) raises no event at all.
    const bool event = impl_->dirty.exchange(false) || queued || operationChanged;
    bool changed = false;
    if (panelVisible) {
        const auto nowMs = static_cast<unsigned long long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch())
                .count());
        if (impl_->panelRefresh.Due(true, nowMs)) changed = RefreshDevices();
    } else {
        // Hiding resets the panel's cadence, so the next open reads at once.
        (void)impl_->panelRefresh.Due(false, 0);
        changed = impl_->refresh.Due(event) && RefreshDevices();
    }

    // A scan answer that landed is the scan view's new list. An inquiry publishes
    // twice — the cached list first, the inquiry when it ends — and each one is
    // folded in here, on the UI thread, which is what keeps `discovered_`
    // single-threaded and puts rows on screen without waiting for the inquiry.
    bool scanAnswer = false;
    std::vector<core::BluetoothDeviceInfo> scanResult;
    {
        std::lock_guard<std::mutex> lock(impl_->scan->mutex);
        if (impl_->scan->published) {
            impl_->scan->published = false;
            scanResult = impl_->scan->result;
            scanAnswer = true;
        }
    }
    if (scanAnswer) {
        if (!core::SameDevices(discovered_, scanResult)) {
            discovered_ = std::move(scanResult);
            changed = true;
        }
    }
    // Reclaim a worker that finished since the last poll; joining is instant once
    // it stopped and it never blocks on Windows.
    if (!impl_->scan->running.load() && impl_->scanWorker.joinable()) impl_->scanWorker.join();

    const core::BluetoothAdapterState adapter = CurrentState();
    if (NoteAdapter(adapter)) changed = true;
    return changed;
}

bool Bluetooth::SetAdapterOn(bool on) {
    if (!impl_->radio) {
        core::Log(L"bluetooth: adapter state change refused; no Bluetooth radio");
        return false;
    }

    RadioAccessStatus status = RadioAccessStatus::Unspecified;
    try {
        status = impl_->radio.SetStateAsync(on ? RadioState::On : RadioState::Off).get();
    } catch (const winrt::hresult_error& error) {
        core::Log(L"bluetooth: set adapter state failed (0x%08X)",
                  static_cast<unsigned>(error.code()));
        return false;
    }

    if (status != RadioAccessStatus::Allowed) {
        core::Log(L"bluetooth: Windows refused the change (status %d)", static_cast<int>(status));
        return false;
    }

    // The read-back is the truth, like the Wi-Fi radio: Windows can accept the
    // call and still end up in another state. It is also where a radio that came
    // back is noticed as such, which is what starts the settle window.
    NoteAdapter(CurrentState());
    // Switching off disconnects every device and the watcher does not report
    // each one, so the list is re-read on the next poll.
    impl_->dirty.store(true);

    if (adapter_ != core::BluetoothAdapterState::On) {
        // An inquiry in flight belongs to a radio that is now off, and the rows it
        // found are not reachable any more.
        std::lock_guard<std::mutex> lock(impl_->scan->mutex);
        ++impl_->scan->generation;
        impl_->scan->result.clear();
        impl_->scan->published = false;
        discovered_.clear();
    }
    return true;
}

// A scan of the devices Windows can see that are not paired.
//
// The fast path is Bluetooth LE advertising, not association endpoints: measured on
// this machine, a controller's advertisement arrives 165 ms into a scan and resolves
// to its device id in 39 ms, while the AEP inquiry reports nothing before its
// thirty-second window closes (30.016 s measured) — a DeviceInformation watcher does
// not stream either, it answers at the end. So the advertisements are watched, and
// the inquiry runs beside them for classic (BR/EDR) devices and for LE devices that
// do not advertise while unpaired.
//
// A cached AEP read with the inquiry turned off costs milliseconds and was measured
// empty, so it is a free extra and never the thing that makes a row appear.
//
// Each answer replaces the list instead of merging, so a device that left the range
// disappears from the panel instead of lingering from an earlier read.
bool Bluetooth::StartScan() {
    if (adapter_ != core::BluetoothAdapterState::On) return false;

    const std::shared_ptr<ScanSignal> signal = impl_->scan;
    unsigned generation = 0;
    {
        std::lock_guard<std::mutex> lock(signal->mutex);
        if (signal->running.load()) return false;

        // A result that landed and was not folded in yet is kept: it is still the
        // newest answer the panel has, and Poll() will pick it up.
        signal->running.store(true);
        generation = ++signal->generation;
    }

    // The slot is free, so the previous inquiry has already reported; reclaim it
    // before replacing it.
    if (impl_->scanWorker.joinable()) impl_->scanWorker.join();

    // The inquiry runs off this thread, so the paired list it filters against is
    // copied first: the UI thread keeps rewriting the original.
    const std::vector<core::BluetoothDeviceInfo> paired = devices_;

    impl_->scanWorker = std::thread([gather = std::make_shared<ScanGather>(), signal, paired,
                                     generation]() mutable {
        gather->signal = signal;
        gather->paired = paired;
        gather->generation = generation;

        const auto stop = [&gather] {
            std::lock_guard<std::mutex> lock(gather->signal->mutex);
            gather->signal->running.store(false);
        };

        unsigned cachedReadable = 0;
        unsigned cachedFailure = 0;

        try {
            // WinRT needs an apartment on the thread that calls it, and every
            // watcher it creates belongs to that apartment.
            winrt::init_apartment(winrt::apartment_type::multi_threaded);

            // Phase one: what Windows already knows, with the inquiry turned off.
            // It costs milliseconds (measured: 77 ms classic, 26 ms LE against
            // 30.016 ms for the inquiry) and it is free when Windows has something
            // cached. It is not the fast path on its own: measured on this machine,
            // an unpaired device the inquiry had just found was still not in that
            // cache, so the advertisements below are what make a row appear.
            std::vector<core::BluetoothDeviceInfo> cached;
            for (std::size_t family = 0; family < 2; ++family) {
                std::vector<core::BluetoothDeviceInfo> rows =
                    EnumerateNearby(NearbySelector(family, false), &cachedReadable, &cachedFailure);
                cached.insert(cached.end(), std::make_move_iterator(rows.begin()),
                              std::make_move_iterator(rows.end()));
            }
            {
                std::lock_guard<std::mutex> lock(gather->rowsMutex);
                gather->rows = cached;
            }
            // An empty cached read publishes nothing: the panel keeps the rows it
            // already has until this scan hears something, instead of blanking the
            // list every time the view restarts its inquiry.
            if (!cached.empty() && !PublishScan(*gather, cached)) {
                winrt::uninit_apartment();
                stop();
                return;
            }

            // Phase two: the air, watched instead of waited on.
            //
            // Bluetooth LE advertisements are the fast path. Measured on this
            // machine: the first advertisement of the controller arrives 165 ms
            // into the scan (name at 279 ms), while the association-endpoint
            // inquiry reports nothing until its window closes 30.016 s later. The
            // callback only queues an address; the bytes of work (resolving it to
            // an id) happen on this thread in the loop below.
            BluetoothLEAdvertisementWatcher advertisements;
            bool advertising = false;
            winrt::event_token advertisementToken{};
            try {
                advertisements.ScanningMode(BluetoothLEScanningMode::Active);
                advertisementToken = advertisements.Received(
                    [gather](const BluetoothLEAdvertisementWatcher&,
                             const BluetoothLEAdvertisementReceivedEventArgs& args) {
                        std::lock_guard<std::mutex> lock(gather->adsMutex);
                        const unsigned long long address = args.BluetoothAddress();
                        if (std::find(gather->resolved.begin(), gather->resolved.end(), address) !=
                            gather->resolved.end()) {
                            return;
                        }
                        if (std::find(gather->advertised.begin(), gather->advertised.end(),
                                      address) != gather->advertised.end()) {
                            return;
                        }
                        gather->advertised.push_back(address);
                    });
                advertisements.Start();
                advertising = true;
            } catch (const winrt::hresult_error& error) {
                gather->failure.store(static_cast<unsigned>(error.code()));
            }

            // The inquiry stays open beside the advertisements: it is what finds
            // classic (BR/EDR) devices and LE devices that do not advertise while
            // unpaired. Both answers are the same list.
            std::array<NearbyWatch, 2> watches;
            unsigned started = 0;

            for (std::size_t family = 0; family < watches.size(); ++family) {
                NearbyWatch& watch = watches[family];
                try {
                    watch.watcher = DeviceInformation::CreateWatcher(NearbySelector(family, true));

                    // The callbacks hold the shared block, never this thread's
                    // stack: a device reported after the worker returned must not
                    // reach freed memory.
                    watch.addedToken = watch.watcher.Added(
                        [gather](const DeviceWatcher&, const DeviceInformation& info) {
                            AddNearbyRow(*gather, info);
                        });
                    watch.completedToken = watch.watcher.EnumerationCompleted(
                        [gather](const DeviceWatcher&, const IInspectable&) {
                            gather->completed.fetch_add(1);
                        });
                    watch.stoppedToken = watch.watcher.Stopped(
                        [gather](const DeviceWatcher&, const IInspectable&) {
                            gather->completed.fetch_add(1);
                        });

                    watch.watcher.Start();
                    ++started;
                    gather->readable.fetch_add(1);
                } catch (const winrt::hresult_error& error) {
                    gather->failure.store(static_cast<unsigned>(error.code()));
                    StopNearbyWatch(watch);
                }
            }

            // Wait for the radios, not for a clock, and drain the advertised
            // addresses on the way: Windows reports the end of the enumeration,
            // and kScanWindow is only the backstop for a watcher that never
            // finishes.
            const auto deadline = std::chrono::steady_clock::now() + kScanWindow;
            for (;;) {
                DrainAdvertisements(*gather);

                const bool finished =
                    started == 0 || gather->completed.load() >= static_cast<int>(started);
                if (finished || std::chrono::steady_clock::now() >= deadline) break;
                if (ScanAbandoned(*gather)) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(150));
            }

            // Handlers off before the apartment goes away, then the final answer:
            // what the cached pass found plus everything the two paths heard.
            if (advertising) {
                try {
                    advertisements.Received(advertisementToken);
                    advertisements.Stop();
                } catch (const winrt::hresult_error&) {
                }
            }
            for (NearbyWatch& watch : watches) StopNearbyWatch(watch);
            DrainAdvertisements(*gather);
            winrt::uninit_apartment();

            std::vector<core::BluetoothDeviceInfo> final;
            {
                std::lock_guard<std::mutex> lock(gather->rowsMutex);
                final = gather->rows;
            }
            const bool anyRead = cachedReadable > 0 || gather->readable.load() > 0 ||
                                 advertising || !final.empty();
            // Every list refused is "nothing found", not a stale list from an
            // earlier read.
            if (!anyRead) final.clear();
            if (!PublishScan(*gather, std::move(final))) {
                stop();
                return;
            }

            const unsigned failure =
                cachedFailure != 0 ? cachedFailure : gather->failure.load();
            if (!anyRead && failure != 0) {
                std::lock_guard<std::mutex> lock(gather->signal->mutex);
                if (gather->signal->generation == gather->generation &&
                    !gather->signal->loggedFailure) {
                    gather->signal->loggedFailure = true;
                    core::Log(L"bluetooth: scan failed (0x%08X)", failure);
                }
            }
            stop();
        } catch (const winrt::hresult_error& error) {
            core::Log(L"bluetooth: scan failed (0x%08X)",
                      static_cast<unsigned>(error.code()));
            stop();
        }
    });

    return true;
}

bool Bluetooth::Scanning() const {
    return impl_->scan->running.load();
}

void Bluetooth::StopScan() {
    {
        std::lock_guard<std::mutex> lock(impl_->scan->mutex);
        // The generation bump is what makes a late answer nobody's; the worker also
        // sees it and closes its watchers instead of waiting out the window.
        ++impl_->scan->generation;
        impl_->scan->published = false;
        impl_->scan->running.store(false);
    }

    // The rows belong to the scan that found them: a scan view that opens starts
    // empty and fills from what is in the air now.
    discovered_.clear();
}

bool Bluetooth::Pair(const std::wstring& id) {
    return StartOperation(id, DeviceOperation::Pairing);
}

bool Bluetooth::Unpair(const std::wstring& id) {
    return StartOperation(id, DeviceOperation::Unpairing);
}

// Pairing can take seconds and Windows answers on its own schedule, so it runs
// on a worker thread and the panel paints a spinner instead of a frozen bar. The
// worker owns a shared copy of the attempt state and nothing else, which is what
// makes Shutdown safe: the thread may outlive the bar without touching it.
bool Bluetooth::StartOperation(const std::wstring& id, DeviceOperation operation) {
    if (id.empty()) return false;
    if (operation == DeviceOperation::Pairing &&
        adapter_ != core::BluetoothAdapterState::On) {
        core::Log(L"bluetooth: pairing refused; the adapter is not on");
        return false;
    }

    const std::shared_ptr<OpSignal> signal = impl_->operation;
    unsigned generation = 0;
    {
        std::lock_guard<std::mutex> lock(signal->mutex);
        if (signal->status.state == OperationState::Running) return false;

        signal->status.operation = operation;
        signal->status.state = OperationState::Running;
        signal->status.failure = core::PairFailure::None;
        signal->status.removal = core::RemovalOutcome::Removed;
        signal->status.id = id;
        generation = ++signal->generation;
    }
    signal->changed.store(false);

    // The slot is free, so a previous worker has already finished; reclaim it
    // before replacing it.
    if (impl_->worker.joinable()) impl_->worker.join();

    // A removal asks every endpoint of the device, which needs the list: copied
    // here, because the UI thread keeps rewriting the original.
    const std::vector<core::BluetoothDeviceInfo> known = devices_;

    impl_->worker = std::thread([signal, id, known, operation, generation] {
        core::PairFailure failure = core::PairFailure::ConnectionFailed;
        core::RemovalOutcome removal = core::RemovalOutcome::Removed;

        try {
            // WinRT needs an apartment on the thread that calls it; the UI
            // thread's STA is not this thread's to use.
            winrt::init_apartment(winrt::apartment_type::multi_threaded);

            if (operation == DeviceOperation::Pairing) {
                failure = PairBluetoothDevice(id);
            } else {
                removal = RemoveBluetoothDevice(id, known);
                if (removal == core::RemovalOutcome::Removed) {
                    failure = core::PairFailure::None;
                }
            }

            winrt::uninit_apartment();
        } catch (const winrt::hresult_error& error) {
            core::Log(L"bluetooth: %s failed (0x%08X)",
                      operation == DeviceOperation::Pairing ? L"pairing" : L"unpairing",
                      static_cast<unsigned>(error.code()));
        }

        core::Log(L"bluetooth: %s %s",
                  operation == DeviceOperation::Pairing ? L"pairing" : L"unpairing",
                  failure == core::PairFailure::None ? L"succeeded" : L"failed");

        std::lock_guard<std::mutex> lock(signal->mutex);
        // A result for an older attempt is not this attempt's outcome.
        if (signal->generation != generation) return;

        signal->status.failure = failure;
        signal->status.removal = removal;
        signal->status.state =
            failure == core::PairFailure::None ? OperationState::Succeeded : OperationState::Failed;
        signal->changed.store(true);
    });

    return true;
}

DeviceOperationStatus Bluetooth::Operation() const {
    std::lock_guard<std::mutex> lock(impl_->operation->mutex);
    return impl_->operation->status;
}

void Bluetooth::ClearOperation() {
    std::lock_guard<std::mutex> lock(impl_->operation->mutex);
    // A running attempt is not the panel's to forget: ClearOperation reports a
    // result the panel already applied.
    if (impl_->operation->status.state == OperationState::Running) return;
    impl_->operation->status = {};
    impl_->operation->changed.store(false);
}

} // namespace bruma::platform

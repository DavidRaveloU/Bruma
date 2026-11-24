#include "platform/bluetooth.h"

#include <algorithm>
#include <array>
#include <atomic>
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
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>

#include "core/log.h"

namespace bruma::platform {

namespace {

using winrt::Windows::Devices::Bluetooth::BluetoothConnectionStatus;
using winrt::Windows::Devices::Bluetooth::BluetoothDevice;
using winrt::Windows::Devices::Bluetooth::BluetoothLEDevice;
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

// Events are what moves the model. This many polls without one still re-reads
// the list, so a change the watcher missed, or a watcher that stopped, cannot
// freeze it. Forty polls is ten seconds of the bar's timer.
constexpr unsigned kPollsBetweenRescans = 40;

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

    try {
        if (IsLowEnergyId(device->id)) {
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

    // The user's answer, a policy or a radio switch: the panel can only report
    // it, a second click changes nothing.
    case DevicePairingResultStatus::AccessDenied:
    case DevicePairingResultStatus::AuthenticationNotAllowed:
    case DevicePairingResultStatus::AuthenticationFailure:
    case DevicePairingResultStatus::PairingCanceled:
    case DevicePairingResultStatus::RejectedByHandler:
    case DevicePairingResultStatus::ProtectionLevelCouldNotBeMet:
    case DevicePairingResultStatus::RequiredHandlerNotRegistered:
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

core::PairFailure UnpairFailureOf(DeviceUnpairingResultStatus status) {
    switch (status) {
    case DeviceUnpairingResultStatus::Unpaired:
    case DeviceUnpairingResultStatus::AlreadyUnpaired:
        return core::PairFailure::None;
    case DeviceUnpairingResultStatus::AccessDenied:
        return core::PairFailure::Denied;
    default:
        break;
    }
    return core::PairFailure::ConnectionFailed;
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
    bool finished = false;            // guarded by mutex
    bool loggedFailure = false;       // guarded by mutex
    unsigned generation = 0;          // guarded by mutex
    std::atomic<bool> running{false};
};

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

    unsigned pollsSinceRefresh = 0;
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
        impl_->scan->finished = false;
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

bool Bluetooth::RefreshDevices() {
    std::vector<core::BluetoothDeviceInfo> next;
    unsigned readableLists = 0;

    try {
        const Selectors selectors = PairedSelectors();
        for (const winrt::hstring& selector : selectors) {
            try {
                for (const auto& info : DeviceInformation::FindAllAsync(selector).get()) {
                    core::BluetoothDeviceInfo device;
                    const bool queried = ReadDevice(info, &device);
                    if (!queried && !impl_->loggedDeviceFailure) {
                        impl_->loggedDeviceFailure = true;
                        core::Log(L"bluetooth: connection state of %s unavailable",
                                  device.id.c_str());
                    }
                    next.push_back(std::move(device));
                }
                ++readableLists;
            } catch (const winrt::hresult_error& error) {
                if (!impl_->loggedRefreshFailure) {
                    impl_->loggedRefreshFailure = true;
                    core::Log(L"bluetooth: paired device read failed (0x%08X)",
                              static_cast<unsigned>(error.code()));
                }
            }
        }
    } catch (const winrt::hresult_error& error) {
        if (!impl_->loggedRefreshFailure) {
            impl_->loggedRefreshFailure = true;
            core::Log(L"bluetooth: paired device read failed (0x%08X)",
                      static_cast<unsigned>(error.code()));
        }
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
            watch.watcher = DeviceInformation::CreateWatcher(selectors[i]);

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

void Bluetooth::NoteChange(const wchar_t* id) {
    if (!impl_->accepting.load(std::memory_order_relaxed)) return;

    impl_->dirty.store(true, std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(impl_->queueMutex);
    if (!id || impl_->queuedIds.size() >= kMaxQueuedIds) return;
    impl_->queuedIds.emplace_back(id);
}

bool Bluetooth::Poll() {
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

    bool refresh = impl_->dirty.exchange(false) || queued || operationChanged;
    if (refresh) {
        impl_->pollsSinceRefresh = 0;
    } else if (impl_->pollsSinceRefresh + 1 >= kPollsBetweenRescans) {
        impl_->pollsSinceRefresh = 0;
        refresh = true;
    } else {
        ++impl_->pollsSinceRefresh;
    }

    bool changed = refresh && RefreshDevices();

    // An inquiry that finished is the scan view's new list. Folding it in here,
    // on the UI thread, is what keeps `discovered_` single-threaded.
    bool scanFinished = false;
    std::vector<core::BluetoothDeviceInfo> scanResult;
    {
        std::lock_guard<std::mutex> lock(impl_->scan->mutex);
        if (impl_->scan->finished) {
            impl_->scan->finished = false;
            scanResult = std::move(impl_->scan->result);
            impl_->scan->result.clear();
            scanFinished = true;
        }
    }
    if (scanFinished) {
        if (impl_->scanWorker.joinable()) impl_->scanWorker.join();
        if (!core::SameDevices(discovered_, scanResult)) {
            discovered_ = std::move(scanResult);
            changed = true;
        }
    }

    const core::BluetoothAdapterState adapter = CurrentState();
    if (adapter != adapter_) {
        adapter_ = adapter;
        changed = true;
    }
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
    // call and still end up in another state.
    adapter_ = CurrentState();
    // Switching off disconnects every device and the watcher does not report
    // each one, so the list is re-read on the next poll.
    impl_->dirty.store(true);

    if (adapter_ != core::BluetoothAdapterState::On) {
        // An inquiry in flight belongs to a radio that is now off, and the rows it
        // found are not reachable any more.
        std::lock_guard<std::mutex> lock(impl_->scan->mutex);
        ++impl_->scan->generation;
        impl_->scan->result.clear();
        impl_->scan->finished = false;
        discovered_.clear();
    }
    return true;
}

// A scan is one enumeration of the devices Windows can see and that are not
// paired. It replaces the list instead of merging, so a device that left the
// range disappears from the panel.
//
// Measured on this machine: one inquiry takes 30 s, per radio. The old scan ran
// it on the UI thread and froze the bar for half a minute; asking twice in a row
// would double that, so the inquiry belongs on a worker, like pairing.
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

    impl_->scanWorker = std::thread([signal, paired, generation] {
        std::vector<core::BluetoothDeviceInfo> next;
        unsigned readableLists = 0;
        unsigned failure = 0;

        try {
            // WinRT needs an apartment on the thread that calls it.
            winrt::init_apartment(winrt::apartment_type::multi_threaded);

            const Selectors selectors = NearbySelectors();
            for (const winrt::hstring& selector : selectors) {
                try {
                    for (const auto& info : DeviceInformation::FindAllAsync(selector).get()) {
                        core::BluetoothDeviceInfo device;
                        device.id = info.Id().c_str();
                        device.name = info.Name().c_str();

                        // A row here means "in range, not paired": the panel must
                        // not claim a link for a pairing that does not exist, nor
                        // offer a device it already lists. Windows' LE selector
                        // returns devices it merely knows (IssueInquiry false),
                        // and the pad in the user's hands is one of them, so the
                        // reading and the paired list both have a say.
                        device.paired = false;
                        device.connected = false;
                        if (!core::IsPairCandidate(device)) continue;
                        if (core::ContainsDevice(paired, device.id)) continue;

                        bool reportedPaired = false;
                        try {
                            const auto pairing = info.Pairing();
                            if (pairing) reportedPaired = pairing.IsPaired();
                        } catch (const winrt::hresult_error&) {
                        }
                        if (reportedPaired) continue;

                        next.push_back(std::move(device));
                    }
                    ++readableLists;
                } catch (const winrt::hresult_error& error) {
                    failure = static_cast<unsigned>(error.code());
                }
            }

            winrt::uninit_apartment();
        } catch (const winrt::hresult_error& error) {
            failure = static_cast<unsigned>(error.code());
        }

        // Every list refused: the answer is "nothing found", not a stale list
        // from the previous inquiry.
        if (readableLists == 0) next.clear();
        core::NormalizeDevices(next);

        std::lock_guard<std::mutex> lock(signal->mutex);
        // A result for a scan this object no longer owns is nobody's answer.
        if (signal->generation != generation) {
            signal->running.store(false);
            return;
        }

        if (readableLists == 0 && failure != 0 && !signal->loggedFailure) {
            signal->loggedFailure = true;
            core::Log(L"bluetooth: scan failed (0x%08X)", failure);
        }

        signal->result = std::move(next);
        signal->finished = true;
        signal->running.store(false);
    });

    return true;
}

bool Bluetooth::Scanning() const {
    return impl_->scan->running.load();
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
        signal->status.id = id;
        generation = ++signal->generation;
    }
    signal->changed.store(false);

    // The slot is free, so a previous worker has already finished; reclaim it
    // before replacing it.
    if (impl_->worker.joinable()) impl_->worker.join();

    impl_->worker = std::thread([signal, id, operation, generation] {
        core::PairFailure failure = core::PairFailure::ConnectionFailed;

        try {
            // WinRT needs an apartment on the thread that calls it; the UI
            // thread's STA is not this thread's to use.
            winrt::init_apartment(winrt::apartment_type::multi_threaded);

            const auto info = DeviceInformation::CreateFromIdAsync(id).get();
            if (operation == DeviceOperation::Pairing) {
                failure = PairFailureOf(info.Pairing().PairAsync().get().Status());
            } else {
                failure = UnpairFailureOf(info.Pairing().UnpairAsync().get().Status());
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

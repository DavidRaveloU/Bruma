#include "core/bluetooth_device.h"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>

#include "core/ordinal.h"

namespace bruma::core {

namespace {

// An address is 17 characters: six hex pairs with colons between them. Grouping
// the check per character keeps it a single pass and rejects a shifted tail.
constexpr std::size_t kAddressLength = 17;

bool IsHexDigit(wchar_t c) {
    return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F');
}

bool IsBluetoothAddress(std::wstring_view text) {
    if (text.size() != kAddressLength) return false;

    for (std::size_t i = 0; i < kAddressLength; ++i) {
        if (i % 3 == 2) {
            if (text[i] != L':') return false;
        } else if (!IsHexDigit(text[i])) {
            return false;
        }
    }
    return true;
}

wchar_t FoldToLower(wchar_t c) {
    return c >= L'A' && c <= L'F' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
}

// Windows promises no order, so the list is the panel's order: connected first,
// then by name, and the id settles the rest so an unchanged set cannot reshuffle.
bool Before(const BluetoothDeviceInfo& left, const BluetoothDeviceInfo& right) {
    if (left.connected != right.connected) return left.connected;

    const int names = CompareOrdinal(left.name, right.name);
    if (names != 0) return names < 0;

    return CompareOrdinal(left.id, right.id) < 0;
}

// Which of two readings of the same device is the row. A live link is the most
// informative state, a name is what the row shows, and the id settles a tie so
// the same set always normalizes the same way.
bool BetterReading(const BluetoothDeviceInfo& candidate, const BluetoothDeviceInfo& current) {
    if (candidate.connected != current.connected) return candidate.connected;

    const bool candidateNamed = !candidate.name.empty();
    const bool currentNamed = !current.name.empty();
    if (candidateNamed != currentNamed) return candidateNamed;

    return CompareOrdinal(candidate.id, current.id) < 0;
}

struct KeyedDevice {
    std::wstring key;
    BluetoothDeviceInfo device;
};

// One row per physical device. A dual-mode device arrives once per radio with
// different ids, so identity is the Bluetooth address, not the id; the readings
// merge (a link or a pairing seen by either radio counts) instead of one
// replacing the other.
void CollapseDuplicates(std::vector<BluetoothDeviceInfo>& devices) {
    std::vector<KeyedDevice> unique;
    unique.reserve(devices.size());

    for (const BluetoothDeviceInfo& device : devices) {
        const std::wstring key = DeviceKeyFromId(device.id);
        const auto kept = std::find_if(unique.begin(), unique.end(),
                                       [&key](const KeyedDevice& candidate) {
                                           return candidate.key == key;
                                       });
        if (kept == unique.end()) {
            unique.push_back(KeyedDevice{key, device});
            continue;
        }

        BluetoothDeviceInfo& row = kept->device;
        const bool connected = row.connected || device.connected;
        const bool paired = row.paired || device.paired;
        if (BetterReading(device, row)) row = device;
        row.connected = connected;
        row.paired = paired;
    }

    devices.clear();
    devices.reserve(unique.size());
    for (KeyedDevice& entry : unique) devices.push_back(std::move(entry.device));
}

} // namespace

void NormalizeDevices(std::vector<BluetoothDeviceInfo>& devices) {
    CollapseDuplicates(devices);
    std::sort(devices.begin(), devices.end(), Before);
}

std::wstring DeviceKeyFromId(const std::wstring& id) {
    // Only the tail is examined: both real shapes end with the device's own
    // address, and a tail that is not one proves nothing about the device.
    if (id.size() < kAddressLength) return id;

    const std::wstring_view tail(id.data() + (id.size() - kAddressLength), kAddressLength);
    if (!IsBluetoothAddress(tail)) return id;

    // A separator before the address is what makes it a field instead of the
    // end of some longer word.
    if (id.size() > kAddressLength) {
        const wchar_t before = id[id.size() - kAddressLength - 1];
        if (before != L'-' && before != L'#') return id;
    }

    std::wstring key = L"bt:";
    key.reserve(kAddressLength + 3);
    for (const wchar_t c : tail) key.push_back(FoldToLower(c));
    return key;
}

bool IsPairedState(bool reportedPaired, bool connected) {
    return reportedPaired || connected;
}

bool IsPairCandidate(const BluetoothDeviceInfo& device) {
    return !device.id.empty() && !device.paired && !device.connected;
}

bool ContainsDevice(const std::vector<BluetoothDeviceInfo>& devices, const std::wstring& id) {
    if (id.empty()) return false;

    const std::wstring key = DeviceKeyFromId(id);
    const auto found = std::find_if(devices.begin(), devices.end(),
                                    [&key](const BluetoothDeviceInfo& device) {
                                        return !device.id.empty() &&
                                               DeviceKeyFromId(device.id) == key;
                                    });
    return found != devices.end();
}

bool SameDevices(const std::vector<BluetoothDeviceInfo>& left,
                 const std::vector<BluetoothDeviceInfo>& right) {
    if (left.size() != right.size()) return false;

    for (std::size_t i = 0; i < left.size(); ++i) {
        if (!(left[i] == right[i])) return false;
    }

    return true;
}

bool IsPairedRow(const BluetoothDeviceInfo& device) {
    // The row's own reading, which already folds in the live link
    // (core::IsPairedState): Windows calls a connected controller unpaired, and
    // hiding a device in the user's hands would be worse than showing a pairing
    // Windows is unsure about.
    return device.paired || device.connected;
}

void KeepOnlyPaired(std::vector<BluetoothDeviceInfo>& devices) {
    // The paired selector answers with every cached device, so the list it built
    // holds rows Windows does not call paired. Dropping them is what makes a
    // removed device leave the panel instead of coming straight back.
    devices.erase(std::remove_if(devices.begin(), devices.end(),
                                 [](const BluetoothDeviceInfo& device) {
                                     return !IsPairedRow(device);
                                 }),
                  devices.end());
}

std::vector<std::wstring> UnpairTargets(const std::wstring& id,
                                        const std::vector<BluetoothDeviceInfo>& known) {
    std::vector<std::wstring> targets;
    if (id.empty()) return targets;

    // The row the user acted on is asked first: when it is the endpoint that
    // holds the pairing, one call is enough.
    const std::wstring key = DeviceKeyFromId(id);
    targets.push_back(id);

    // Then every other endpoint of the same physical device. Windows keeps the
    // pairing on whichever endpoint it likes and answers AlreadyUnpaired for the
    // rest, so asking one id is how a removal reports success and removes nothing.
    for (const BluetoothDeviceInfo& device : known) {
        if (device.id.empty()) continue;
        if (DeviceKeyFromId(device.id) != key) continue;
        const bool seen = std::find(targets.begin(), targets.end(), device.id) != targets.end();
        if (!seen) targets.push_back(device.id);
    }
    return targets;
}

std::vector<BluetoothDeviceInfo> WithoutPaired(std::vector<BluetoothDeviceInfo> discovered,
                                               const std::vector<BluetoothDeviceInfo>& paired) {
    std::vector<BluetoothDeviceInfo> candidates;
    candidates.reserve(discovered.size());

    for (BluetoothDeviceInfo& device : discovered) {
        // By identity, not by id string: the paired list may carry the classic id
        // of a device the scan found over LE.
        if (ContainsDevice(paired, device.id)) continue;
        candidates.push_back(std::move(device));
    }
    return candidates;
}

std::wstring WithoutInquiry(const std::wstring& selector) {
    // GetDeviceSelectorFromPairingState(false) asks for paired devices *or* an
    // inquiry, and the inquiry half is what makes the query take half a minute.
    // Turning that clause into an AND on IssueInquiry:=False asks Windows for the
    // answer it already has. Only that exact clause is rewritten; any other
    // selector is returned untouched, because a rewrite without a reason is a bug
    // waiting to happen.
    constexpr std::wstring_view kInquiryOr =
        L"OR System.Devices.Aep.Bluetooth.IssueInquiry:=System.StructuredQueryType.Boolean#True";
    constexpr std::wstring_view kInquiryAnd =
        L"AND System.Devices.Aep.Bluetooth.IssueInquiry:=System.StructuredQueryType.Boolean#False";

    const std::size_t at = selector.find(kInquiryOr);
    if (at == std::wstring::npos) return selector;

    std::wstring cached = selector;
    cached.replace(at, kInquiryOr.size(), kInquiryAnd);
    return cached;
}

} // namespace bruma::core

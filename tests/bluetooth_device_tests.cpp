#include "check.h"

#include <string>
#include <vector>

#include "core/bluetooth_device.h"

using bruma::core::BluetoothDeviceInfo;
using bruma::core::DeviceKeyFromId;
using bruma::core::IsPairCandidate;
using bruma::core::IsPairedState;
using bruma::core::NormalizeDevices;
using bruma::core::SameDevices;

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

std::vector<std::wstring> Ids(const std::vector<BluetoothDeviceInfo>& devices) {
    std::vector<std::wstring> order;
    order.reserve(devices.size());
    for (const BluetoothDeviceInfo& device : devices) order.push_back(device.id);
    return order;
}

// --- NormalizeDevices: order -------------------------------------------------

void ConnectedLeads() {
    // The connected device leads even though every other name sorts before it.
    std::vector<BluetoothDeviceInfo> devices{
        Make(L"id-a", L"Alpha"),
        Make(L"id-z", L"Zulu", true),
        Make(L"id-m", L"Mike"),
    };
    NormalizeDevices(devices);

    const std::vector<std::wstring> order = Ids(devices);
    CHECK(order.size() == 3);
    CHECK(order[0] == L"id-z");
    CHECK(order[1] == L"id-a");
    CHECK(order[2] == L"id-m");

    // Normalizing reorders the list; it must not rewrite what a row shows.
    CHECK(devices[0].connected);
    CHECK(devices[0].name == L"Zulu");
}

void NameAscending() {
    std::vector<BluetoothDeviceInfo> devices{
        Make(L"id-3", L"Mouse"),
        Make(L"id-1", L"Headphones"),
        Make(L"id-2", L"Keyboard"),
    };
    NormalizeDevices(devices);

    const std::vector<std::wstring> order = Ids(devices);
    CHECK(order[0] == L"id-1");
    CHECK(order[1] == L"id-2");
    CHECK(order[2] == L"id-3");
}

void NameSortIgnoresCase() {
    // Ordinal, case-insensitive: Windows' own list does not move "buds" between
    // "Bravo" and "Charlie" on every scan just because of its capital letter.
    std::vector<BluetoothDeviceInfo> devices{
        Make(L"id-c", L"Charlie"),
        Make(L"id-b", L"buds"),
        Make(L"id-a", L"Bravo"),
    };
    NormalizeDevices(devices);

    const std::vector<std::wstring> order = Ids(devices);
    CHECK(order[0] == L"id-a");
    CHECK(order[1] == L"id-b");
    CHECK(order[2] == L"id-c");
}

void EqualNamesBreakOnId() {
    // Two devices can share a friendly name; without a final tie-break their
    // relative order follows the enumeration and the list flickers.
    std::vector<BluetoothDeviceInfo> first{Make(L"id-b", L"Buds"), Make(L"id-a", L"Buds")};
    std::vector<BluetoothDeviceInfo> second{Make(L"id-a", L"Buds"), Make(L"id-b", L"Buds")};

    NormalizeDevices(first);
    NormalizeDevices(second);

    CHECK(Ids(first) == Ids(second));
    CHECK(Ids(first)[0] == L"id-a");
    CHECK(Ids(first)[1] == L"id-b");
}

void NamesDifferingOnlyInCaseAreTotal() {
    // Folding makes "buds" and "Buds" equal, so the order still needs to be
    // decided by something, or the same set can normalize two ways.
    std::vector<BluetoothDeviceInfo> first{Make(L"id-1", L"buds"), Make(L"id-2", L"Buds")};
    std::vector<BluetoothDeviceInfo> second{Make(L"id-2", L"Buds"), Make(L"id-1", L"buds")};

    NormalizeDevices(first);
    NormalizeDevices(second);

    CHECK(Ids(first) == Ids(second));
}

void OrderIsIndependentOfInputOrder() {
    const std::vector<BluetoothDeviceInfo> alpha{Make(L"id-1", L"Alpha")};
    const std::vector<BluetoothDeviceInfo> bravo{Make(L"id-2", L"Bravo")};
    const std::vector<BluetoothDeviceInfo> charlie{Make(L"id-3", L"Charlie")};
    const std::vector<BluetoothDeviceInfo> delta{Make(L"id-4", L"Delta", true)};

    // The same set as Windows might enumerate it, and as the panel must show it:
    // connected first, then by name.
    const std::vector<BluetoothDeviceInfo> canonical{delta[0], alpha[0], bravo[0], charlie[0]};

    std::vector<std::vector<BluetoothDeviceInfo>> permutations{
        {delta[0], charlie[0], bravo[0], alpha[0]},
        {bravo[0], delta[0], alpha[0], charlie[0]},
        {charlie[0], alpha[0], delta[0], bravo[0]},
    };

    for (std::vector<BluetoothDeviceInfo>& permutation : permutations) {
        NormalizeDevices(permutation);
        CHECK(SameDevices(permutation, canonical));
    }
}

void NormalizeIsIdempotent() {
    std::vector<BluetoothDeviceInfo> devices{
        Make(L"id-2", L"Keyboard"), Make(L"id-1", L"Headphones", true), Make(L"id-3", L"apple"),
    };
    NormalizeDevices(devices);
    const std::vector<std::wstring> once = Ids(devices);
    const std::vector<BluetoothDeviceInfo> snapshot = devices;

    NormalizeDevices(devices);
    CHECK(Ids(devices) == once);
    CHECK(SameDevices(devices, snapshot));
}

// --- NormalizeDevices: uniqueness -------------------------------------------

void DuplicateIdsCollapse() {
    // One row per device, always: the same interface id twice would draw the
    // same device twice and take two hits for one click.
    std::vector<BluetoothDeviceInfo> devices{
        Make(L"id-1", L"Headphones"),
        Make(L"id-1", L"Headphones"),
        Make(L"id-2", L"Keyboard"),
    };
    NormalizeDevices(devices);

    CHECK(devices.size() == 2);
    CHECK(Ids(devices)[0] == L"id-1");
    CHECK(Ids(devices)[1] == L"id-2");
}

void DuplicateKeepsTheConnectedReading() {
    // Windows can report a device twice while its pairing settles. Keeping the
    // blind first row could show a connected device as merely paired, so the
    // connected reading wins whichever position it arrives in.
    std::vector<BluetoothDeviceInfo> late{Make(L"id-1", L"Headphones"),
                                          Make(L"id-1", L"Headphones", true)};
    NormalizeDevices(late);
    CHECK(late.size() == 1);
    CHECK(late[0].connected);

    std::vector<BluetoothDeviceInfo> early{Make(L"id-1", L"Headphones", true),
                                           Make(L"id-1", L"Headphones")};
    NormalizeDevices(early);
    CHECK(early.size() == 1);
    CHECK(early[0].connected);
}

void EmptyAndSingle() {
    std::vector<BluetoothDeviceInfo> empty;
    NormalizeDevices(empty);
    CHECK(empty.empty());

    std::vector<BluetoothDeviceInfo> single{Make(L"id-only", L"Only", true)};
    NormalizeDevices(single);
    CHECK(single.size() == 1);
    CHECK(single[0].id == L"id-only");
    CHECK(single[0].connected);
}

// --- SameDevices ------------------------------------------------------------

void SameDevicesIdentical() {
    const std::vector<BluetoothDeviceInfo> devices{
        Make(L"id-1", L"Headphones", true), Make(L"id-2", L"Keyboard"),
    };
    CHECK(SameDevices(devices, devices));
}

void SameDevicesEmpty() {
    const std::vector<BluetoothDeviceInfo> none;
    CHECK(SameDevices(none, none));
    CHECK(SameDevices(none, std::vector<BluetoothDeviceInfo>{Make(L"id-1", L"Buds")}) == false);
    CHECK(SameDevices(std::vector<BluetoothDeviceInfo>{Make(L"id-1", L"Buds")}, none) == false);
}

void SameDevicesDetectsSize() {
    const std::vector<BluetoothDeviceInfo> one{Make(L"id-1", L"Buds")};
    const std::vector<BluetoothDeviceInfo> two{Make(L"id-1", L"Buds"), Make(L"id-2", L"Mouse")};
    CHECK(SameDevices(one, two) == false);
}

void SameDevicesDetectsEachField() {
    const BluetoothDeviceInfo base = Make(L"id-1", L"Buds", true, true);

    BluetoothDeviceInfo otherId = base;
    otherId.id = L"id-9";
    BluetoothDeviceInfo otherName = base;
    otherName.name = L"Mouse";
    BluetoothDeviceInfo disconnected = base;
    disconnected.connected = false;
    BluetoothDeviceInfo unpaired = base;
    unpaired.paired = false;

    const std::vector<BluetoothDeviceInfo> expected{base};
    CHECK(SameDevices(expected, std::vector<BluetoothDeviceInfo>{otherId}) == false);
    CHECK(SameDevices(expected, std::vector<BluetoothDeviceInfo>{otherName}) == false);
    CHECK(SameDevices(expected, std::vector<BluetoothDeviceInfo>{disconnected}) == false);
    CHECK(SameDevices(expected, std::vector<BluetoothDeviceInfo>{unpaired}) == false);
}

void SameDevicesIsOrderSensitive() {
    // The contract: compare normalized lists. Two orders of the same devices are
    // a repaint, because the rows moved on screen.
    const std::vector<BluetoothDeviceInfo> ascending{Make(L"id-1", L"Alpha"),
                                                     Make(L"id-2", L"Bravo")};
    const std::vector<BluetoothDeviceInfo> descending{Make(L"id-2", L"Bravo"),
                                                      Make(L"id-1", L"Alpha")};
    CHECK(SameDevices(ascending, descending) == false);
}

void SameDevicesAfterNormalizeIgnoresEnumerationOrder() {
    // The reason it exists: Windows may hand the same set in any order, and an
    // unchanged set must not read as a change.
    std::vector<BluetoothDeviceInfo> first{Make(L"id-1", L"Alpha"), Make(L"id-2", L"Bravo", true)};
    std::vector<BluetoothDeviceInfo> second{Make(L"id-2", L"Bravo", true), Make(L"id-1", L"Alpha")};

    NormalizeDevices(first);
    NormalizeDevices(second);
    CHECK(SameDevices(first, second));
}

// --- DeviceKeyFromId --------------------------------------------------------
//
// Windows exposes a dual-mode device once per radio it speaks, under two
// different interface ids that only share the Bluetooth address. The key is what
// lets the list see them as one device. The ids below are the two shapes Windows
// actually produces, and the address is the one measured from the Xbox
// controller on this machine.

void KeyFromBleId() {
    CHECK(DeviceKeyFromId(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb") ==
          L"bt:ec:83:50:f3:98:eb");
}

void KeyFromClassicId() {
    // Classic (BR/EDR) ids carry the same address after the separator.
    CHECK(DeviceKeyFromId(L"Bluetooth#Bluetooth8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb") ==
          L"bt:ec:83:50:f3:98:eb");
}

void KeyIsTheSameForBothRadios() {
    // The whole point: the two enumerations collapse into one row.
    const std::wstring ble =
        DeviceKeyFromId(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb");
    const std::wstring classic =
        DeviceKeyFromId(L"Bluetooth#Bluetooth8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb");
    CHECK(ble == classic);
    CHECK(ble.empty() == false);
}

void KeyIgnoresAddressCase() {
    // An address is hex: Windows is free to report it in either case.
    CHECK(DeviceKeyFromId(L"BluetoothLE#BluetoothLE8C:68:8B:E0:33:B1-EC:83:50:F3:98:EB") ==
          L"bt:ec:83:50:f3:98:eb");
    CHECK(DeviceKeyFromId(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-EC:83:50:f3:98:eb") ==
          L"bt:ec:83:50:f3:98:eb");
}

void KeyFallsBackToTheWholeId() {
    // No readable address means no proof two ids are the same device: keeping the
    // id as its own key can show a duplicate row, never merge two devices.
    const std::wstring usb = L"USB\\VID_0BDA&PID_A728\\00E04C239987";
    CHECK(DeviceKeyFromId(usb) == usb);

    const std::wstring opaque = L"id-1";
    CHECK(DeviceKeyFromId(opaque) == opaque);

    // Trailing text after the address: the tail is not an address any more.
    const std::wstring decorated =
        L"Bluetooth#Bluetooth8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb#extra";
    CHECK(DeviceKeyFromId(decorated) == decorated);
}

void KeyRejectsMalformedAddresses() {
    const std::wstring notHex = L"Bluetooth#Bluetooth8c:68:8b:e0:33:b1-zz:83:50:f3:98:eb";
    CHECK(DeviceKeyFromId(notHex) == notHex);

    // Address glued to a prefix instead of preceded by a separator.
    const std::wstring glued = L"BluetoothLE#BluetoothLEAec:83:50:f3:98:eb";
    CHECK(DeviceKeyFromId(glued) == glued);
}

void KeyOfEmptyIsEmpty() {
    CHECK(DeviceKeyFromId(L"").empty());
}

// --- IsPairedState ----------------------------------------------------------
//
// Windows said `IsPaired == false` for the Xbox controller on this machine while
// it was connected and usable. A live link is proof of a pairing, so the flag the
// panel shows is the OR of the two readings.

void PairedStateFollowsTheLink() {
    CHECK(IsPairedState(true, false));
    CHECK(IsPairedState(true, true));
    CHECK(IsPairedState(false, true));
    CHECK(IsPairedState(false, false) == false);
}

// --- IsPairCandidate --------------------------------------------------------
//
// The scan view offers devices to pair. A device Windows already pairs, or one
// that is connected right now, is not a candidate: offering it would ask the user
// to pair something that is already paired.

void PairCandidatesAreUnpairedAndLoose() {
    CHECK(IsPairCandidate(Make(L"id-1", L"Buds", false, false)));
    CHECK(IsPairCandidate(Make(L"id-1", L"Buds", false, true)) == false);
    CHECK(IsPairCandidate(Make(L"id-1", L"Buds", true, true)) == false);
    CHECK(IsPairCandidate(Make(L"id-1", L"Buds", true, false)) == false);

    // A row that cannot be acted on is not a candidate either.
    CHECK(IsPairCandidate(Make(L"", L"Ghost", false, false)) == false);
}

// --- NormalizeDevices: one row per physical device --------------------------

void DualModeEnumerationCollapsesToOneRow() {
    // The same controller as both enumerations report it.
    std::vector<BluetoothDeviceInfo> devices{
        Make(L"Bluetooth#Bluetooth8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb",
             L"Xbox Wireless Controller"),
        Make(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb",
             L"Xbox Wireless Controller", true),
    };
    NormalizeDevices(devices);

    CHECK(devices.size() == 1);
    CHECK(devices[0].connected);
    // The connected reading is the row: its id is the one an action can use.
    CHECK(devices[0].id == L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb");
}

void DualModeMergeKeepsBothFlags() {
    // One radio pairs, the other holds the live link: the row is paired either
    // way, and that is what "Remove device" acts on.
    std::vector<BluetoothDeviceInfo> devices{
        Make(L"Bluetooth#Bluetooth8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb", L"Headset", false,
             true),
        Make(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb", L"Headset"),
    };
    NormalizeDevices(devices);

    CHECK(devices.size() == 1);
    CHECK(devices[0].paired);
    CHECK(devices[0].connected == false);
}

void DualModeWithoutALinkStillPicksOneRowDeterministically() {
    // Neither radio holds a link: the id decides which reading is the row, so the
    // name cannot follow the enumeration order.
    const std::wstring classic = L"Bluetooth#Bluetooth8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb";
    const std::wstring ble = L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb";

    std::vector<BluetoothDeviceInfo> first{Make(classic.c_str(), L"Zulu"), Make(ble.c_str(), L"Alpha")};
    std::vector<BluetoothDeviceInfo> second{Make(ble.c_str(), L"Alpha"), Make(classic.c_str(), L"Zulu")};

    NormalizeDevices(first);
    NormalizeDevices(second);

    CHECK(first.size() == 1);
    CHECK(SameDevices(first, second));
}

void DistinctAddressesDoNotCollapse() {
    // Two controllers are two rows.
    std::vector<BluetoothDeviceInfo> devices{
        Make(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb",
             L"Xbox Wireless Controller", true),
        Make(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ff:00:11:22:33:44",
             L"Xbox Wireless Controller"),
    };
    NormalizeDevices(devices);

    CHECK(devices.size() == 2);
}

// --- ContainsDevice ---------------------------------------------------------
//
// The scan view must not offer what the paired list already shows. Windows' LE
// selector returns devices it knows without pairing them (IssueInquiry false), so
// the controller in the user's hand came back as "ready to pair"; the paired list
// is the authority, and identity is the address, not the id string.

void ContainsDeviceByExactId() {
    const std::vector<BluetoothDeviceInfo> paired{
        Make(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb", L"Pad", true)};
    CHECK(bruma::core::ContainsDevice(
        paired, L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb"));
}

void ContainsDeviceAcrossRadios() {
    // Same pad, the other radio's id: still the same device.
    const std::vector<BluetoothDeviceInfo> paired{
        Make(L"Bluetooth#Bluetooth8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb", L"Pad")};
    CHECK(bruma::core::ContainsDevice(
        paired, L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb"));
}

void ContainsDeviceRejectsOthers() {
    const std::vector<BluetoothDeviceInfo> paired{
        Make(L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ec:83:50:f3:98:eb", L"Pad")};

    CHECK(bruma::core::ContainsDevice(
              paired, L"BluetoothLE#BluetoothLE8c:68:8b:e0:33:b1-ff:00:11:22:33:44") == false);
    CHECK(bruma::core::ContainsDevice(paired, L"id-other") == false);
    CHECK(bruma::core::ContainsDevice(paired, L"") == false);

    const std::vector<BluetoothDeviceInfo> none;
    CHECK(bruma::core::ContainsDevice(none, L"anything") == false);
}

} // namespace

void RunBluetoothDeviceTests() {
    ConnectedLeads();
    NameAscending();
    NameSortIgnoresCase();
    EqualNamesBreakOnId();
    NamesDifferingOnlyInCaseAreTotal();
    OrderIsIndependentOfInputOrder();
    NormalizeIsIdempotent();
    DuplicateIdsCollapse();
    DuplicateKeepsTheConnectedReading();
    EmptyAndSingle();
    SameDevicesIdentical();
    SameDevicesEmpty();
    SameDevicesDetectsSize();
    SameDevicesDetectsEachField();
    SameDevicesIsOrderSensitive();
    SameDevicesAfterNormalizeIgnoresEnumerationOrder();
    KeyFromBleId();
    KeyFromClassicId();
    KeyIsTheSameForBothRadios();
    KeyIgnoresAddressCase();
    KeyFallsBackToTheWholeId();
    KeyRejectsMalformedAddresses();
    KeyOfEmptyIsEmpty();
    PairedStateFollowsTheLink();
    PairCandidatesAreUnpairedAndLoose();
    DualModeEnumerationCollapsesToOneRow();
    DualModeMergeKeepsBothFlags();
    DualModeWithoutALinkStillPicksOneRowDeterministically();
    DistinctAddressesDoNotCollapse();
    ContainsDeviceByExactId();
    ContainsDeviceAcrossRadios();
    ContainsDeviceRejectsOthers();
}

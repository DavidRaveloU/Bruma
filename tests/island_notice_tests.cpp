#include "check.h"

#include "core/island_notice.h"

using namespace bruma::core;

namespace {

BluetoothDeviceInfo Device(const wchar_t* id, const wchar_t* name, bool connected) {
    BluetoothDeviceInfo info;
    info.id = id;
    info.name = name;
    info.connected = connected;
    info.paired = true;
    return info;
}

} // namespace

void RunIslandNoticeTests() {
    // The first read only primes: what is connected at startup is not news.
    ConnectionTracker tracker;
    CHECK(tracker.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Mouse", true)}).empty());

    // A device that connects after that is announced once, by name.
    auto arrived = tracker.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Mouse", true),
                                    Device(L"BTHENUM#Dev-11:22:33:44:55:66", L"AirPods Pro", true)});
    CHECK(arrived.size() == 1);
    CHECK(arrived[0] == L"AirPods Pro");
    CHECK(tracker.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Mouse", true),
                           Device(L"BTHENUM#Dev-11:22:33:44:55:66", L"AirPods Pro", true)})
              .empty());

    // Dropping off and coming back is a new connection; paired-only devices are not.
    CHECK(tracker.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Mouse", true),
                           Device(L"BTHENUM#Dev-11:22:33:44:55:66", L"AirPods Pro", false)})
              .empty());
    CHECK(tracker.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Mouse", true),
                           Device(L"BTHENUM#Dev-11:22:33:44:55:66", L"AirPods Pro", true)})
              .size() == 1);

    // Switching it off is a departure, by the name it had; coming back is not a second one.
    ConnectionTracker away;
    away.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Pad", true)});
    away.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Pad", false)});
    CHECK(away.Left().size() == 1);
    CHECK(away.Left()[0] == L"Pad");
    away.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Pad", false)});
    CHECK(away.Left().empty());
    // Removed from the list altogether is a departure too.
    away.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Pad", true)});
    away.Observe({});
    CHECK(away.Left().size() == 1);

    // A device with no name is not announced; two ids of one physical device count once.
    ConnectionTracker other;
    other.Observe({});
    CHECK(other.Observe({Device(L"BTHENUM#Dev-00:00:00:00:00:a1", L"", true)}).empty());
    ConnectionTracker dual;
    dual.Observe({});
    CHECK(dual.Observe({Device(L"BTHENUM#Dev-aa:bb:cc:dd:ee:ff", L"Pad", true),
                        Device(L"BTHLE#Dev-aa:bb:cc:dd:ee:ff", L"Pad", true)})
              .size() == 1);

    // Drive letters from a volume's unit mask.
    CHECK(DriveLettersFromMask(0).empty());
    CHECK(DriveLettersFromMask(1ul << 4) == L"E");
    CHECK(DriveLettersFromMask((1ul << 0) | (1ul << 25)) == L"AZ");
    CHECK(DriveLettersFromMask(0xFC000000ul).empty()); // bits past Z: are not drives

    // What the island shows of copied text.
    CHECK(ClipboardGlance(L"hello") == L"hello");
    CHECK(ClipboardGlance(L"  a \r\n\t b  ") == L"a b");
    CHECK(ClipboardGlance(L"   \r\n ").empty());
    CHECK(ClipboardGlance(L"").empty());
    const std::wstring cut = ClipboardGlance(std::wstring(100, L'x'), 10);
    CHECK(cut.size() == 10);
    CHECK(cut.back() == L'…');
    CHECK(ClipboardGlance(std::wstring(10, L'x'), 10).size() == 10); // exactly fits: untouched
}

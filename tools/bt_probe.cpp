// Drives platform::Bluetooth exactly as the bar does (Init, StartScan, Poll,
// Pair, Unpair) and prints what Windows answered, with timings.
//
// It exists because the Bluetooth paths can only be verified against real
// hardware, and the panel needs a mouse, a GPU and a bar on screen. This needs
// none of them:
//
//   bt_probe                      init, paired list, one full scan with timings
//   bt_probe stop                 the same, abandoning the scan after one second
//   bt_probe pair <device id>     one pairing attempt, then the paired list
//   bt_probe unpair <device id>   one removal, then the paired list
//
// The ids are the ones the panel shows (`BluetoothLE#BluetoothLE<host>-<device>`),
// and the lines platform::Bluetooth writes land in
// %LOCALAPPDATA%\Bruma\logs\bruma.log as usual.
#include <windows.h>

#include <objbase.h>

#include <chrono>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>

#include "core/bluetooth_device.h"
#include "core/log.h"
#include "platform/bluetooth.h"

namespace {

const char* AdapterText(bruma::core::BluetoothAdapterState state) {
    switch (state) {
    case bruma::core::BluetoothAdapterState::On:
        return "on";
    case bruma::core::BluetoothAdapterState::Off:
        return "off";
    case bruma::core::BluetoothAdapterState::Unavailable:
        break;
    }
    return "unavailable";
}

void PrintRows(const char* label, const std::vector<bruma::core::BluetoothDeviceInfo>& rows) {
    std::printf("%s: %zu row(s)\n", label, rows.size());
    for (const bruma::core::BluetoothDeviceInfo& row : rows) {
        std::wprintf(L"    %s  [%s]  paired=%d connected=%d\n", row.id.c_str(), row.name.c_str(),
                     row.paired ? 1 : 0, row.connected ? 1 : 0);
    }
}

} // namespace

int main(int argc, char** argv) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    bruma::platform::Bluetooth bluetooth;
    const auto initStart = std::chrono::steady_clock::now();
    const bool ok = bluetooth.Init();
    const auto initMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - initStart)
                            .count();

    std::printf("init: %s in %lld ms, adapter %s\n", ok ? "ok" : "failed",
                static_cast<long long>(initMs), AdapterText(bluetooth.Adapter()));
    PrintRows("paired", bluetooth.Devices());

    const std::string command = argc > 1 ? argv[1] : "";
    const std::wstring id = argc > 2 ? std::wstring(argv[2], argv[2] + std::strlen(argv[2]))
                                     : std::wstring();

    if (command == "pair" || command == "unpair") {
        const auto start = std::chrono::steady_clock::now();
        const bool began = command == "pair" ? bluetooth.Pair(id) : bluetooth.Unpair(id);
        std::printf("%s: %s\n", command.c_str(), began ? "started" : "refused");

        if (began) {
            for (;;) {
                const bruma::platform::DeviceOperationStatus status = bluetooth.Operation();
                if (status.state != bruma::platform::OperationState::Running) {
                    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now() - start)
                                        .count();
                    std::printf("%s: state=%d failure=%d removal=%d in %lld ms\n", command.c_str(),
                                static_cast<int>(status.state), static_cast<int>(status.failure),
                                static_cast<int>(status.removal), static_cast<long long>(ms));
                    break;
                }
                bluetooth.Poll();
                Sleep(100);
            }
            bluetooth.ClearOperation();
            bluetooth.Poll();
            PrintRows("paired after", bluetooth.Devices());
        }

        bluetooth.Shutdown();
        CoUninitialize();
        return 0;
    }

    const auto scanStart = std::chrono::steady_clock::now();
    if (!bluetooth.StartScan()) {
        std::printf("scan: refused\n");
    } else {
        long long firstRowsMs = -1;
        long long lastPublishMs = 0;
        long long stopAfter = command == "stop" ? 1000 : -1;
        while (bluetooth.Scanning()) {
            if (bluetooth.Poll()) {
                const long long at = std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::steady_clock::now() - scanStart)
                                         .count();
                if (firstRowsMs < 0 && !bluetooth.Discovered().empty()) firstRowsMs = at;
                lastPublishMs = at;
            }
            const long long elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now() - scanStart)
                                          .count();
            if (stopAfter > 0 && elapsed >= stopAfter) {
                std::printf("scan: stopping at %lld ms\n", elapsed);
                bluetooth.StopScan();
                break;
            }
            Sleep(50);
        }

        const auto stopStart = std::chrono::steady_clock::now();
        while (bluetooth.Scanning()) Sleep(20);
        const auto stopMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - stopStart)
                                .count();

        const long long totalMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                      std::chrono::steady_clock::now() - scanStart)
                                      .count();

        bluetooth.Poll();
        std::printf("scan: finished in %lld ms, first rows at %lld ms, last publish at %lld ms\n",
                    totalMs, firstRowsMs, lastPublishMs);
        if (stopAfter > 0) {
            std::printf("scan: scanning() false %lld ms after the stop was asked\n", stopMs);
        }
        PrintRows("nearby", bluetooth.Discovered());
    }

    bluetooth.Shutdown();
    CoUninitialize();
    return 0;
}

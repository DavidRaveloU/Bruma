# ADR 0004 — Wi-Fi radio control via Windows.Devices.Radios

Status: accepted

## Context

Turning the Wi-Fi radio on and off is not a WLAN API operation in practice. Two candidate
paths existed and both were measured on the target machine (Windows 11, 3 PHYs reported by
the interface):

| Path | Result |
|---|---|
| `WlanSetInterface(wlan_intf_opcode_radio_state)` with 1 PHY | `87` (ERROR_INVALID_PARAMETER) |
| `WlanSetInterface(wlan_intf_opcode_radio_state)` with all 3 PHYs | `87` (ERROR_INVALID_PARAMETER) |
| `Windows.Devices.Radios` (`Radio::SetStateAsync`) | works: `On -> Off` returned `Allowed`, restored to `On` |

`WlanQueryInterface` with the same opcode reads the state correctly, so the failure is
specific to setting it.

## Decision

Own the radio through `Windows.Devices.Radios` with C++/WinRT, which ships with the Windows
SDK and needs only `windowsapp.lib`. Keep WlanAPI for every other Wi-Fi operation:
enumeration, connection, profiles and deletion.

## Consequences

- C++/WinRT becomes a build dependency of `bruma_platform`; it stays header-only and pulls
  no runtime to ship.
- The app must not call `winrt::init_apartment()`: `wWinMain` already initialises COM as
  apartment-threaded, which is what the WinRT calls require.
- `RadioAccessStatus` can be `DeniedByUser` or `DeniedBySystem`; the UI must report the
  refusal instead of pretending the toggle worked.
- The radio handle is cached; `Poll()` keeps the visible state honest when the user changes
  it from Windows itself.

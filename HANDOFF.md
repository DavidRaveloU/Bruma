# Bruma — handoff

Everything a new agent needs to continue this project without re-discovering it the hard way.
Read this file top to bottom before touching code. Then read `odd/tasks/bruma-bar.md`.

---

## 1. What this is

**Bruma** is a Linux-flavoured shell for Windows: a floating top bar (not a tiling WM, not a
theme), written from scratch in **C++20 + Win32 + Direct2D + DirectComposition**.

- Repo: `C:\Users\David\Projects\Shell\Bruma` (git, remote `github.com/DavidRaveloU/Bruma`)
- Reference/inspiration: `C:\Users\David\Projects\Shell\WacOS` — a mature macOS-styled shell
  in pure Win32 C++ (~105k lines). **Read it for techniques, never copy its structure.**
  It has no layer separation, process-global state and 33 KB of known problems.

## 2. Build and verify

```powershell
cd C:\Users\David\Projects\Shell\Bruma
cmake --preset windows-x64
cmake --build --preset windows-x64
.\build\windows-x64\Release\bruma_tests.exe     # must print "0 failures"
.\build\windows-x64\Release\bt_probe.exe        # Bluetooth paths without a mouse
```

Toolchain on this machine: Visual Studio 18 (2026), Windows SDK 10.0.26100, CMake with the
default VS generator (no Ninja installed).

**The GUI must be closed before building the exe.** A running `Bruma.exe` locks
`build\windows-x64\Release\Bruma.exe` and the link fails with `LNK1104`. That is a file lock,
not a code error. Kill the process first (`Get-Process Bruma | Stop-Process -Force`).

## 3. Architecture (do not violate it)

Dependency direction, enforced by CMake targets — a wrong `#include` fails to link:

```
core <- platform <- gfx <- ui <- shell <- app
```

| Target | Contents |
|---|---|
| `bruma_core` | pure logic, no UI, no GPU: `link_state`, `wifi_network`, `wifi_connection`, `log`, `paths` |
| `bruma_platform` | Win32/COM: `appbar`, `display`, `audio`, `network`, `focus` |
| `bruma_gfx` | `device` (D3D11+D2D+DComp), `surface` (DComp surface per HWND) |
| `bruma_ui` | `theme` tokens, `layout` (pure geometry), `primitives` |
| `bruma_shell` | `bar`, `volume_popover`, `network_panel`, `bluetooth_panel` |
| `app` | `main.cpp`: bootstrap, message loop, timers, wiring |

Rules that matter:

- **Geometry is pure and testable.** `ui::ComputeBarLayout(widthDip, heightDip)` returns every
  rect. Anything positional goes there, never inside a paint function.
- **Everything is in DIPs.** Convert to pixels only at window boundaries (`dpi/96`).
- **Business rules live in `core` with tests** (ordering, link classification, phase mapping).
- **No stubs.** If something cannot be done yet, it must not pretend: no fake rows, no dead
  menu items, no "coming soon" text.

## 4. Current state

### Working and verified on screen
- Floating bar, always on top, reserves a 50 DIP work-area strip via `SHAppBarMessage`
  (`ABM_NEW` / `ABM_SETPOS`), hides on fullscreen apps (ACM notification + foreground rect check).
- Responsive: elements drop by priority as the bar narrows; property test sweeps 320→4096 DIP.
- Volume: click opens a panel (flyout), mute button and slider inside, drag/wheel, click-away closes.
- Network: real list from `WlanGetAvailableNetworkList`, deduped by SSID, sorted connected-first
  then signal desc then SSID, internal scroll with draggable bar, Wi-Fi on/off switch
  (`Windows.Devices.Radios` via C++/WinRT), connect to saved profiles, disconnect.
- Password form for new networks: native `EDIT` in its own host window, dots mask, working eye
  toggle, Cancel/Connect, disabled field + spinner while connecting.
- Right-click on a saved network → Connect / Properties / Forget.
- Ethernet wins the network glyph over Wi-Fi.
- Microphone icon, click toggles capture mute.
- Bluetooth (S33) **phase 1 and 2 — panel**: click on the Bluetooth slot opens a 300x260 DIP
  flyout under the icon with the adapter switch in the header, the paired devices (name plus
  the real `Connected`/`Paired` state, accent dot on the connected one), an empty-state line
  per situation ("No Bluetooth adapter" / "Bluetooth is off" / "No paired devices"), and a
  "Pair new device" footer button. The footer opens the scan view: nearby unpaired devices
  from Windows, "Searching for devices…" while it scans, click a row to pair (spinner on the
  title, list inert, Cancel the only live control), the translated failure reason under the
  title on error, and Cancel back to the list. A right click on a paired row opens a
  one-item menu, "Remove device", which unpairs on a worker thread and reports refusal in a
  line above the rows. The switch drives `Windows.Devices.Radios`; with the radio off the
  list is not shown and Pair is inert. Verified on screen: panel renders, scan view opens,
  radio off/on with the notice and the disabled button, Escape closes, an outside click
  closes, reopening resets to the paired list.
  Rules live in `core::PairingSession` and `core::NoticeFor` (tests), geometry in
  `ui::ComputeBluetoothPanelLayout` (tests), Windows in `platform::Bluetooth`
  (`StartScan`/`Pair`/`Unpair`, scan and pair on worker threads — see ADR 0006 and 0007).
- Bluetooth **pair, remove and scan on real hardware — verified 2026-11-24** (ADR 0008). An Xbox
  Wireless Controller, unpaired, in pairing mode:
  - *Scan*: the first row is on screen **326 ms** after the scan starts. It used to be 30 210 ms.
    The fast path is a `BluetoothLEAdvertisementWatcher` resolved through
    `BluetoothLEDevice::FromBluetoothAddressAsync` (39 ms, same AEP id); the AEP inquiry still
    runs beside it for classic devices and still bounds the scan at its ~30 s window. The cached
    AEP read (`IssueInquiry:=False`) measured 0 devices even seconds after an inquiry had found the
    controller, so it is a cheap extra, not the fix.
  - *Pair*: `bluetooth: pairing attempt 1 -> status 0 (paired), confirmed=yes` in 1 439 ms. It
    failed before because the parameterless `PairAsync()` registers no ceremony and every device
    that asks to be confirmed answers `RequiredHandlerNotRegistered`. The panel now registers
    confirm-only, and a PIN-requiring device says so instead of "pairing failed".
  - *Remove*: `unpaired (0)`, `still paired: no`, one row before, zero after, 259 ms. It "did
    nothing" before for two reasons: `AlreadyUnpaired` was mapped to success, and the paired
    selector also returns every cached device, so the row came straight back.
  - `tools/bt_probe.exe` reproduces all three without a mouse: `bt_probe`, `bt_probe stop`,
    `bt_probe pair <id>`, `bt_probe unpair <id>`.
- Bluetooth LE devices are part of the list (ADR 0007, ADR 0008). Verified against hardware: an Xbox
  Wireless Controller paired over BLE shows as `Xbox Wireless Controller / Connected` with the
  accent dot and `1 device` in the header, and the scan view does not offer it as "Ready to
  pair". Windows files a device under the radio it speaks, so every enumeration asks twice
  (classic + LE); the connection state comes from `BluetoothLEDevice::ConnectionStatus`, and
  `paired` is `IsPaired || connected` because Windows reports `IsPaired == false` for the
  controller while it is connected (`core::IsPairedState`).
- Bluetooth radio cycle and the context menu — **fixed 2026-11-24** (ADR 0009):
  - Switching the radio off and on with a device paired used to take **10.5 s** for the row to
    come back while the controller reconnected at once. Two causes: the read taken right after
    the switch answered with nothing *and* consumed the only reason to read again, and the
    device watchers stop with the radio and were never restarted. Now the list is read on every
    poll while the radio settles (`core::ListRefresh`, tests) and `RestartWatcher` brings the
    watchers back on every `Off → On`. Measured with `bt_probe radio`: **0.8–1.6 s**.
  - A context menu that was dismissed used to leave the mouse capture on its own hidden window
    (`ShowWindow(SW_HIDE)` does not release it — measured), so every later click went to a
    window nobody could see: the switch and *Pair new device* were dead until the panel was
    closed and reopened. `CloseMenu` releases it in both panels. Proven with the capture window
    before the fix (`class="BrumaBluetoothMenu" visible=0`) and after (`00000000`).
- `17.689 checks, 0 failures` — the Bluetooth panel model and layout suites add 4.440 checks,
  the LE / dual-radio rules add 23, the removal / scan / pairing rules (ADR 0008) add 57, and
  the refresh policy (ADR 0009) adds 19; the previous 13.137 still pass.

### Known broken / unfinished
1. **The connection attempt never fails.** Notifications log `msm code=8 → ignored` forever, so
   the phase stays `Authenticating`, the spinner spins indefinitely, and a wrong password never
   produces an error. **This is the highest-value fix**: without it "wrong password" does not exist.
   Start by reading the `network:` lines in
   `%LOCALAPPDATA%\Bruma\logs\bruma.log` while attempting a wrong password.
2. **Properties dialog opens disabled** until the user clicks elsewhere or Alt+Tabs. It is the
   window-foreground lock. Tried and failed: passing the panel as owner, `BringToFront` before the
   call, a watcher thread that calls `SetForegroundWindow`, and `SwitchToThisWindow`. The user
   parked this; do not burn cycles on it without new evidence.
3. Workspaces (left cluster) still show placeholder art: a dot, a clipboard glyph and two dots.
   Not implemented. WacOS `src/shell/mesas.cpp` is the reference.
4. The Dynamic Island (centre) is decorative only: no click, no expansion.
5. System tray not started. This is the hardest piece of the whole bar:
   third-party icons require a fake `Shell_TrayWnd` + `TaskbarCreated` + `WM_COPYDATA`
   (`NOTIFYICONDATA`). WacOS `src/shell/tray.cpp` is the reference.
6. 802.1X / enterprise Wi-Fi, hidden networks (manual SSID): not implemented.
7. "Forget" is implemented but was never verified by the hands of an agent.
8. ~~Mic glyph unmuted uses `TextDim`~~ — outdated: in `bar.cpp` the *volume* icon is the one that uses `TextDim` when not silent, and the mic uses `Text`. Check whether that is intended.
9. `odd/tasks/bruma-bar.md` S11 still documents media 700 / date 820 / 4→3→2; the code uses
   740 / 860 / 5→4→3→2. Update the spec.
10. ~~Bluetooth pairing and removal are still unexercised against hardware.~~ **Done 2026-11-24**
    (ADR 0008): a pair, a removal and a scan were run against the Xbox controller with
    `tools/bt_probe.exe`, and the log holds `pairing succeeded` / `unpairing succeeded`.
    What is still unobserved: a *spare* device whose ceremony needs a PIN (the panel reports
    "needs a PIN" and does not pretend to collect one), and a classic (BR/EDR) device, which is
    found only by the ~30 s inquiry.
11. ~~"Remove device" on an LE device is unverified and may be refused.~~ **Answered**: Windows
    answered `Unpaired` (0) for the controller's endpoint, `still paired: no` after the attempt,
    and the row left the list. When it does answer `AlreadyUnpaired`, `core::UnpairTargets` has
    already asked the device's other endpoint and `core::DecideRemoval` re-reads the list instead
    of trusting the status.

### Not committed
Everything after commit `b3fefbb` is **uncommitted on purpose**: the click redesign, spinner,
stale-error fix, context menu, ethernet priority, `WlanUIEditProfile`, microphone. Run
`git status` first. Do not commit until the feature is demonstrably working; the user prefers a
dirty tree over a history that lies.

## 5. Root causes already found — do not rediscover

These each cost hours. They are the reason several decisions look odd.

| Symptom | Real cause | Fix |
|---|---|---|
| `IDCompositionSurface::BeginDraw` returns `E_INVALIDARG` | device created with `DCompositionCreateDevice(IDXGIDevice*)` has no D2D interop | use `DCompositionCreateDevice2(ID2D1Device*, ...)`, same `ID2D1Device` |
| A child `EDIT` never appears, but holds text | **`WS_EX_NOREDIRECTIONBITMAP` windows do not composite children at all** — even with no DComp content | host native controls in their own `WS_POPUP` top-level window |
| That hosted `EDIT` is invisible with no error | created without `WS_VISIBLE` (`0x400000A0`) | add `WS_VISIBLE` |
| Password field accepts no characters | a subclass that answers unhandled messages with `DefWindowProc` turns the control into a bare window | capture `GetWindowProc` before subclassing and always end with `CallWindowProcW` |
| `WM_GETTEXT` returns empty on another process's Edit | `GetWindowText` is documented to fail cross-process for controls | use `WM_GETTEXTLENGTH` (returns the length directly) |
| Panel closes on its own opening click, or never closes | deciding on one `GetForegroundWindow()` sample; Windows parks the foreground in `ForegroundStaging` | defer the decision ~120 ms and re-check |
| Reveal/hide password button does nothing visible | `EM_SETPASSWORDCHAR` does not repaint | `InvalidateRect` + `UpdateWindow`; also re-assert the field host above the panel |
| Panel keeps foreground from the bar | a `WS_EX_NOACTIVATE` bar never becomes foreground owner, so `SetForegroundWindow` for the flyout is refused | make the bar activatable; panels activate; `BringToFront` uses `AttachThreadInput` |
| Wrong Wi-Fi state (globe while online) | `NLM` connectivity flags say whether traffic flows, not whether the link is wired or wireless | use `GetAdaptersAddresses` (`IfType`) for the medium, NLM only for internet |
| `WlanSetInterface(radio_state)` fails with `87` | not a settable opcode on this build (verified with 1 and with all 3 PHYs) | use `Windows.Devices.Radios` (C++/WinRT, `windowsapp.lib`) |
| `WlanUIEditProfile` shows "requires a newer version of Windows" | wrong `dwClientVersion` | pass `1`, not `2` |
| Bluetooth panel says `0 paired device(s)` with an Xbox controller connected | the classic selector (`Aep.ProtocolId {E0CBF06C-…}`) never returns LE devices; the pad pairs as `BluetoothLE#…` | enumerate **both** selectors and read the link with `BluetoothLEDevice::ConnectionStatus` |
| That controller then shows as unpaired | Windows answers `Pairing.IsPaired() == false` for it while it is connected | `paired = IsPaired \|\| connected` (`core::IsPairedState`, tests) |
| Opening the Bluetooth scan freezes the bar for a minute | a nearby enumeration *is* a Bluetooth inquiry: 30.013 ms classic + 30.015 ms LE, measured, on the UI thread | run the inquiry on a worker thread; `Poll()` folds the result in (ADR 0007) |
| Scanning for a device takes 30 s while Windows' own notification appears at once | `FindAllAsync` and even `DeviceInformation` watchers answer only when the inquiry window closes (first row at 30.210 s) | watch **BLE advertisements** and resolve the address with `BluetoothLEDevice::FromBluetoothAddressAsync` (first row at 326 ms, ADR 0008) |
| The cached nearby AEP read shows nothing | `IsPaired:=False AND IssueInquiry:=False` returned 0 devices seconds after an inquiry had found the controller — Windows does not keep unpaired devices in that cache | it is a cheap extra, never the fast path (ADR 0008) |
| "Pair new device" always fails | the parameterless `PairAsync()` registers no ceremony; a device asking to be confirmed answers `RequiredHandlerNotRegistered` (16) | register `PairingRequested`, `Accept()` on `ConfirmOnly`, call `Pairing().Custom().PairAsync(ConfirmOnly)` (ADR 0008) |
| "Remove device" reports success and the row stays | `AlreadyUnpaired` was mapped to success, and `GetDeviceSelectorFromPairingState(true)` also returns every *cached* device, so the row came back | `core::KeepOnlyPaired`, `core::UnpairTargets`, `core::DecideRemoval` — re-read the list, never trust the status alone (ADR 0008) |
| The paired row takes ~10 s to come back after switching the radio off and on, while the device reconnects at once | (1) the read right after `SetAdapterOn(true)` answers with nothing and consumed the dirty flag, so the next read was the 40-poll backstop; (2) both device watchers answer `Stopped` when the radio goes off and nothing restarted them | `core::ListRefresh` reads on every poll while the radio settles (tests), and `NoteAdapter` restarts the watchers on `Off → On` (ADR 0009) |
| After "Remove device", the whole Bluetooth panel is inert — switch, Pair button, rows — until it is closed and reopened | the context menu takes the mouse capture on press, and **`ShowWindow(SW_HIDE)` does not release it**: the hidden menu keeps receiving every click. Clicking the bar activates it, which releases the capture — hence "reopening fixes it" | `ReleaseCapture()` in the menu's `CloseMenu` (Bluetooth and Wi-Fi panels); measured with `GetGUIThreadInfo(...).hwndCapture` (ADR 0009) |

## 6. Interaction model (settled, do not change silently)

- Panels open **on click**, never on hover. Hover exists only *inside* panels for row feedback.
- An open panel activates and closes when it loses activation (click outside) or Escape.
- Clicking the icon of an open panel closes it.
- The volume icon does not mute; mute lives inside the panel.
- The password form validates **in place**: the user stays in the form on failure, sees the reason
  there, the field keeps its text and is select-all'd. Only success returns to the list.
- While an attempt runs: field disabled, Connect disabled and spinning, Cancel the only live control.

## 7. Documented decisions

Read `docs/adr/`:
- `0001-layered-targets.md` — why static libraries per layer
- `0002-dcomp-device2.md` — the composition device that makes D2D work
- `0003-motion-strategy.md` — seams now, springs later; state repaints, movement uses transforms
- `0004-radio-via-winrt.md` — the measured radio API comparison
- `0005-click-panels.md` — click instead of hover, and why hover fought focus
- `0006-bluetooth-pairing.md` - why pairing runs on a worker thread, and the panel's split
  between `core::PairingSession`, `ui::ComputeBluetoothPanelLayout` and `platform::Bluetooth`
- `0007-bluetooth-le-and-inquiry-worker.md` - why the list and the scan ask two selectors, why a
  connected device counts as paired, and why the inquiry moved off the UI thread
- `0008-pair-remove-and-fast-scan.md` - why pairing registers a ceremony, why removal asks every
  endpoint and then re-reads the list, and why the scan watches advertisements (with the
  measurements that killed the three beliefs before it)
- `0009-radio-cycle-and-menu-capture.md` - why the paired list is read on every poll while a
  radio that just came back settles, why the watcher is restarted with the radio, and why a
  dismissed menu must release the mouse capture (with the measurements)

`odd/tasks/bruma-bar.md` holds: the definition of "bar finished" (a checklist), the numbered
specs `S#`, the task table `T#` with state and evidence, and the log `L#` with the user's own
words. Append changes there; never rewrite history in it.

## 8. How the user works

- Speaks Spanish (Rioplatense). Code, comments and identifiers are **English**.
- Wants things **finished, not scaffolded**. No placeholders, no fake data.
- Wants **subagents** for parallel or self-contained units, and **ECC skills** (`impeccable` for
  UI/feedback) loaded before doing UI work.
- Wants **evidence**: screenshots, log lines, `netsh` output, test counts. Never claim "verified"
  without having observed it.
- Corrects hard when something is sloppy, and is right to: verify before reporting.
- Explicit preferences: no tiling; Linux-flavoured look; mouse-first; bar must never cover
  maximized windows; everything must look right on any screen (DPI 100–300 %, 1280→4K ultrawide).

## 9. Suggested next steps

1. Fix the `Authenticating` loop so failures surface (read the notification log first).
2. Commit the pending work as coherent units once the above is verified.
3. Workspaces in the left cluster (WacOS `mesas.cpp` as reference), then the Dynamic Island.
4. Exercise Bluetooth pair and removal on a spare *classic* (BR/EDR) device: an LE controller is
   now covered (ADR 0008), a classic one is only ever found by the ~30 s inquiry.
5. System tray (hardest).
6. Update `S11` and the mic glyph colour.

## 10. Handy facts

- Log: `%LOCALAPPDATA%\Bruma\logs\bruma.log` (append-only, English lines).
- Settings: `%APPDATA%\Bruma\` (not yet used).
- Bluetooth without a mouse: `build\windows-x64\Release\bt_probe.exe` — no argument for the
  paired list and a timed scan, `stop` to abandon a scan, `pair <id>` / `unpair <id>` to run one
  attempt, `radio` to cycle the adapter and time the paired list's return. It links
  `bruma_platform` + `bruma_core` only: no window, no GPU.
- Test binary links only `bruma_ui` + `bruma_core`: **no window or GPU code is unit-tested**.
  Verification for shell code is build + visual + log, and for the Bluetooth paths the probe
  above.
- The bar reserves 50 DIP at the top; at 300 % scaling that is 13.9 % of a 1080p screen — the
  audit flagged it, it is unresolved.

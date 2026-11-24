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
| `bruma_shell` | `bar`, `volume_popover`, `network_panel` |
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
- `13.094 checks, 0 failures`.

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
8. Mic glyph unmuted uses `TextDim` while neighbours use `Text` — visual inconsistency, one line.
9. `odd/tasks/bruma-bar.md` S11 still documents media 700 / date 820 / 4→3→2; the code uses
   740 / 860 / 5→4→3→2. Update the spec.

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
4. Bluetooth panel, then the system tray (hardest).
5. Update `S11` and the mic glyph colour.

## 10. Handy facts

- Log: `%LOCALAPPDATA%\Bruma\logs\bruma.log` (append-only, English lines).
- Settings: `%APPDATA%\Bruma\` (not yet used).
- Test binary links only `bruma_ui` + `bruma_core`: **no window or GPU code is unit-tested**.
  Verification for shell code is build + visual + log.
- The bar reserves 50 DIP at the top; at 300 % scaling that is 13.9 % of a 1080p screen — the
  audit flagged it, it is unresolved.

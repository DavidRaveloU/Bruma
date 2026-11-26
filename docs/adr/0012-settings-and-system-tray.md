# ADR 0012 - Settings persistence and the system tray

Status: accepted, 2026-11-25
Context: `odd/tasks/bruma-bar.md` T41-T42; ADR 0011 (Do Not Disturb, which is the first setting kept).

## Settings

1. **One flat file**, `%APPDATA%\Bruma\settings.ini` (roaming: the choices are the
   user's, not the machine's). `key=value`, UTF-8, sorted on write. Hand edits survive:
   blank lines, `#` and `;` comments and unknown keys are read and ignored.
2. **`core::Settings` is the pure part** (parse, serialize, typed reads, no I/O) and has
   the tests. `platform::SettingsStore` loads once and writes on every change that alters
   a value, through a temporary file renamed over the real one, so a crash mid-write
   leaves the previous file intact. A missing or unreadable file is not an error.
3. **What is kept so far:** `quiet` (Do Not Disturb) and `tray.shown`.

## System tray

1. **Bruma is the tray, it does not read it.** Apps add icons with `Shell_NotifyIcon`,
   which finds the window of class `Shell_TrayWnd` and sends it a `WM_COPYDATA`. Bruma
   creates its own `Shell_TrayWnd`, topmost and never shown, parses the request (the
   32-bit `NOTIFYICONDATA` layout, whatever the app's bitness) and forwards it to
   Explorer's window with a 300 ms limit, so the Windows taskbar keeps its list too.
   The window is raised again on every tick if something else takes the first place.
2. **`core::TrayRegistry` is the state**: add, modify, delete and set-version by window
   plus id, or by GUID when the app gave one. It tells the caller which icon handles it
   stopped using. Dead windows are pruned (an app that crashed never says delete).
3. **Apps already running are asked to send their icons again** with the `TaskbarCreated`
   broadcast on start (also sent on exit, so they hand them back to Windows) and to
   message-only windows one by one, which a broadcast does not reach.
4. **Known limit.** Some apps ignore `TaskbarCreated` and register only at startup:
   Windows Security's helper and NVIDIA's container do (measured: the message sent
   straight to their windows changes nothing). Their icons reach Bruma only if Bruma was
   already running when they started. Restarting `SecurityHealthSystray.exe` is enough
   for Windows Security; NVIDIA's runs inside a driver service and was left alone. This
   goes away once Bruma is the shell, because it then starts first.
5. **Look**: every icon is redrawn in the bar's text colour. `core::ToInk` keeps the
   icon's transparency as its shape; an icon with detail inside (a logo on a filled
   square) keeps it as lighter and fainter ink, a plain silhouette stays solid. Icons are
   drawn by GDI twice, over black and over white, to recover the alpha of old mask-based
   icons.
6. **Everything starts off the bar.** Only the "more" button is there, and it opens a
   panel listing every icon with an eye to put it on the bar or take it off. The choice
   is remembered by a stable name (tip up to the first line break or colon, else the
   program) in `tray.shown`. The icons live inside the system pill, left of the system
   icons, and give way to the clock and the media block by turning the last slot into
   the "more" button (`ui::ComputeBarLayout`, tested across widths).
7. **A click goes to the app**: `WM_LBUTTONDOWN` and up plus `NIN_SELECT` (left) or
   `WM_CONTEXTMENU` (right) for the version the app asked for, after
   `AllowSetForegroundWindow`. Icons the app marked hidden (`NIS_HIDDEN`) are not listed.

## Not done

- Tooltips on the bar icons, balloon notifications (`NIF_INFO`), and a scrolling panel
  (the list stops at 16 rows).
- A right click on the bar outside an icon still quits Bruma; it is the only way out.

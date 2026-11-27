# ADR 0019: Removing the Windows taskbar

Status: accepted

## Context

Bruma's dock replaces the Windows taskbar, and the taskbar must leave nothing on screen: no
transparent strip, no hover reveal, no space kept free. The taskbar is a window of `explorer.exe`,
which also draws the desktop and serves file windows, so it cannot be closed or told to stop.

Two ways to get there were weighed. Making Bruma the Windows shell in place of Explorer would remove
the process, but Bruma would then have to implement the desktop, its icons, the tray and the file
dialogs' plumbing: far beyond a bar and a dock. Hiding the taskbar windows and keeping them hidden
(what WacOS does) leaves a process nobody can see. The user chose the second.

## Decision

`platform::WindowsTaskbar` (`src/platform/windows_taskbar.*`) while Bruma runs:

- hides `Shell_TrayWnd` and `Shell_SecondaryTrayWnd` of Explorer. The hide is a synchronous
  `ShowWindow`: `ShowWindowAsync` and an asynchronous `SetWindowPos` were measured to hide once and be
  ignored after Explorer's own show, so the taskbar came back. A keeper thread does it, so a hung
  Explorer never blocks the UI thread;
- hides it again at once when Windows shows or creates one (a WinEvent hook wakes the keeper), re-checks
  eight times 120 ms apart, and sweeps every second for anything that raises no event;
- turns autohide off (its reveal strip answers the mouse) and "taskbar on all monitors" off (a second
  taskbar per screen);
- gives back the screen edge a hidden taskbar still reserves, with `SPI_SETWORKAREA` (no
  `SPIF_SENDCHANGE`, which makes Explorer recompute and undo it), and again on `WM_SETTINGCHANGE`
  (`SPI_SETWORKAREA`) and `WM_DISPLAYCHANGE`. Only an edge where the work area ends exactly at the
  taskbar is touched, so the bar and the dock keep their own reservations.

Everything changed is put back on exit, at session end, and after a crash or a kill. The previous
values go to `%LOCALAPPDATA%\Bruma\taskbar-state.txt` (`core::TaskbarState`) before anything changes,
and `BrumaGuard`, the next start of Bruma (`--repair-banners`) and a RunOnce entry restore from it,
as for the notification banners (ADR 0013).

## Consequences

- Explorer keeps running and the hidden windows exist; nothing is drawn and no space is kept.
- Bruma's own `Shell_TrayWnd` (the tray registry, ADR 0012) is never touched: it is not Explorer's.
- The dock must not register as an appbar at the bottom edge: the hidden taskbar is still registered
  there, so `ABM_QUERYPOS` would push the dock up by the taskbar's height. The dock reserves its
  space with `SPI_SETWORKAREA`.
- A taskbar docked at the top is not reclaimed (Bruma's bar is there). Add it if someone needs it.
- A hidden Explorer taskbar is gone for Win+B, taskbar jump lists and its context menu too.

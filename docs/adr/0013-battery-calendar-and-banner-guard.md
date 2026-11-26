# ADR 0013 - Battery, calendar and the banner guard

Status: accepted, 2026-11-25
Context: `odd/tasks/bruma-bar.md` T43-T45; ADR 0011 (toast suppression), ADR 0012.

## Battery and power plans

1. **The battery is always on the bar**, icon and percentage, even on a desktop. A
   machine without a battery is shown full and plugged in (`core::BatteryForDisplay`);
   the panel's status line keeps the truth ("No battery").
2. **It is the fifth of six system icons**, before settings, so only the power button
   follows the control centre. Its slot is wider than an icon (`IconRow::wideIndex`).
   The media block is centred, so that width costs twice as much: media now appears
   from 860 DIP and the date from 980.
3. **The panel lists the Windows power plans** (`PowerEnumerate`) from least to most
   power and switches with `PowerSetActiveScheme`; no admin needed.
4. **`debug.battery`** in `settings.ini` (`55`, `55c`, `55a`, `15`) simulates a battery.

## Calendar

`core::CalendarState` is a pure page machine (days, months, years); the panel only
paints it. Opens from the clock (`Slot::Clock`). Week start follows the locale.

## Banner guard

ADR 0011 turns notification banners off in the registry while Bruma runs and restores
them on exit. A killed or crashed Bruma left them off, so toasts stayed hidden with
Bruma closed. Three layers now:

1. Clean exit and `WM_ENDSESSION` restore everything.
2. **`BrumaGuard.exe`**, started the first time something is changed, waits for
   Bruma's PID and repairs at once. Its parent is the desktop shell, not Bruma, so
   ending Bruma's task does not end it. It skips the repair if a new Bruma already
   owns the singleton mutex.
3. A `RunOnce` entry runs `Bruma.exe --repair-banners` at the next sign-in, covering a
   killed guard. It exists only while something is changed.

Limit: the guard must sit next to `Bruma.exe`; without it only layer 3 applies.

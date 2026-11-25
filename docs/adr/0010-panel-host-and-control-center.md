# ADR 0010 - One host for every bar panel, and the Control Center on top of it

Status: accepted, 2026-11-25
Context: `odd/tasks/bruma-bar.md` S18; ADR 0003 (motion) and ADR 0005 (click panels).

## Problem

Three panels already hung off the bar, and `main.cpp` knew each by name. Adding a slot
meant editing the slot enum, the hit test, "is it visible", "which is open", the
button-up switch and the DPI hide list, plus a copy of the icon-rect helper and of the
`Show*Popover` function. A fourth panel, and a Control Center that hands over to two of
the others, would have made that worse.

## Decisions

1. **`shell::Panel`** is the whole contract: `Show`, `Hide`, `Visible`, `Handle`, `Tick`,
   and `OnScreen` (the window's real visibility, which is what a toggling click must trust
   because a panel hides itself on deactivation before the click lands).
2. **`shell::PanelHost`** owns the rules every panel shares: one open at a time, and the
   toggle protocol from ADR 0005 (`OnMouseActivate`, `OnPress`, `OnRelease`). It is
   header-only and has no Win32 calls of its own, so it is unit-tested with fake panels.
   A new slot is one `Register` call.
3. **`Bar::HitRectDip(Slot)`** replaces three per-slot methods, and one table maps a slot to
   its position in the system pill. `Slot` lives in `shell/slot.h` so the host does not
   depend on the bar.
4. **The Control Center** is a `Panel` bound to the settings slot. Its modules and their
   order come from `core::DefaultControls`, and its grid from
   `ui::ComputeControlCenterLayout`, both pure and tested. The window only paints and routes
   input. It does not know the other panels: a tile's chevron calls a handler the app wires
   to `PanelHost::Show`, which closes the Control Center and opens that slot's panel.
5. **It takes the foreground, like every other panel.** A non-activating model (the macOS
   behaviour) was considered and rejected for now: the Wi-Fi password field needs keyboard
   focus, and every panel closes on `WM_ACTIVATE`. Changing it touches all panels, so it is
   a separate decision.
6. **Motion follows ADR 0003.** `gfx::Surface::Animate` hands the compositor two cubic
   curves (opacity and scale about the top-right corner), so nothing repaints and no frame
   loop runs. The panel keeps one one-shot timer to know when to hide after a close. The
   durations and the start scale are tokens in `ui::theme::motion`. Windows' "Animation
   effects" switch turns it off.
7. **Dark mode** is the one module with a system side effect: `platform::SetDarkTheme`
   writes the per-user Personalize values and broadcasts `ImmersiveColorSet`. No elevation.

## Not in this version

- Brightness: DDC/CI reads take 50 to 200 ms and many monitors do not answer; it needs a
  worker and its own decision.
- Focus Assist, now playing and notifications: no public API (focus), no middle section yet
  (media), and `UserNotificationListener` needs MSIX packaging (notifications).
- User-ordered modules: waits for settings persistence under `%APPDATA%\Bruma`.

## Known limits

- Closing a panel while it is still opening restarts the fade from fully visible, so a very
  fast click away shows a small pop.
- The window code (`platform`, `gfx`, `shell`) is checked by build and by eye; only the
  host, the model and the layout have unit tests.

# ADR 0024: settings window, light theme and languages

Status: accepted. Feature document: `odd/tasks/bruma-settings.md` (specs S1-S6).

## Context

Bruma read about twenty keys of `%APPDATA%\Bruma\settings.ini` once at start, each with its own default
written at the call site. There was no way to change anything without editing the file, no light theme, and
every text was English.

## Decisions

- **One table of preferences** (`core/settings_schema`): key, kind (bool, int in a range, choice, text),
  default, group, and whether "restore defaults" touches it. A read goes through `SettingsStore::Bool/Int/Text`,
  so a default exists once. A value that does not fit its kind (hand-edited) reads as the default.
  The user's own lists (`dock.pinned`, `tray.shown`, `quiet`) and credentials (`spotify.client_id`) are not
  resettable. Keys that are not in the table are never removed.
- **Change listeners**: `SettingsStore::Change/Reset/Set` save and then call every subscriber with the key, on
  the UI thread. A setting that can apply live subscribes in `main.cpp` (theme, language, lyrics button);
  one that is read at the moment of use is live without a listener (island notices, lyrics line); the rest says
  "Applies after restarting Bruma" in the window.
- **Settings window in the Bruma process** (`shell/settings_window`), opened by Win+I through the existing
  low-level keyboard hook (`settings.win_i=0` gives the key back to Windows). Pages are a table of rows
  (toggle, choice, button); a new option is one row plus its schema entry. No separate executable, so nothing
  new in the installer payload.
- **Theme**: the colours of `ui/theme.h` are mutable; `ui::theme::Apply(light)` swaps a dark and a light palette
  (including the glass gradients and the wash colour `Overlay(alpha)`). `appearance.theme` is `system`
  (follows `AppsUseLightTheme`, re-read on `WM_SETTINGCHANGE "ImmersiveColorSet"`), `light` or `dark`. A change
  repaints the bar, the dock and every visible window of the process (`InvalidateOwnWindows`).
- **Languages**: see ADR notes in `odd/tasks/bruma-i18n.md`; each language is one file in `src/core/lang/` and
  one line in the registry; the source audit test fails when a language misses a key or a placeholder.

## Known limits

- Colours that sit on top of screenshots or user content (snip overlay, colour picker, account banner) keep
  fixed colours.
- Reordering bar icons, hiding single bar items and master switches for the bar and island are not built yet.

# Bruma

A floating, composited shell for Windows. C++20 + Win32 + Direct2D + DirectComposition.

## Build

    cmake --preset windows-x64
    cmake --build --preset windows-x64
    ctest --preset windows-x64

Requires Visual Studio 2022+ (MSVC) and the Windows 10/11 SDK.

## Layout

    src/app        bootstrap and wiring only
    src/core       paths, logging, panel and device models (no UI, no GPU)
    src/platform   Win32: windows, appbar, monitors, DPI
    src/gfx        D3D11, Direct2D, DirectComposition, surfaces
    src/ui         theme tokens, layout math, drawing primitives
    src/shell      shell features (bar, panels, later: file manager)
    tests          layout math, no GPU required

Each layer is a static library. Dependencies point one way only:
`core <- platform <- gfx <- ui <- shell <- app`.

## Screenshots

Win+Shift+S opens Bruma's own capture tool; Windows' never appears. The screen is frozen at the
instant of the shortcut, dimmed, and a bar picks what to capture (keys in brackets):

- Region (R): drag. Hold Alt to grow from the centre.
- Window (W or Space): click the window under the pointer.
- Screen (F): click a monitor.

Esc or right click cancels. The result goes to the clipboard and to `Pictures\Screenshots`, and a
thumbnail slides in at the corner (click it to open the file). Hold Ctrl when you capture to keep
it off the disk. Settings in `settings.ini`:

    snip.intercept=0   give Win+Shift+S back to Windows
    snip.save=0        clipboard only
    snip.thumbnail=0   no corner thumbnail

## Colour picker

The eyedropper icon in the bar (after the keyboard, from 1072 DIP wide) freezes the screen and
shows a magnifier of the pixels around the pointer with the colour under it. Click copies it as
HEX; Shift+click copies `rgb()`, Ctrl+click `hsl()`. Arrow keys move the pointer one pixel; Esc
or right click cancels.

## Spotlight

A tap of the Win key opens a search field (Start does not open). Type to find an installed app,
do arithmetic (`2+3*4`, `(10-4)/3`, `2^8`, `15%`), or search the web. Up/Down or Tab choose,
Enter opens (a calculation is copied), Esc clears and then closes; so does clicking away or
tapping Win again. Apps you open often rise in the list; the counts live in
`%APPDATA%\Bruma\spotlight-usage.txt`. `spotlight.enabled=0` turns Spotlight off. With
`spotlight.win_key=0` the Win key is left alone and Spotlight opens with the shortcut in
`spotlight.hotkey` instead (Alt+Space by default; Ctrl, Alt or Win plus a key, never a single key),
which you set in Settings (Win+I) under Spotlight.

## File explorer

Win+E opens a file explorer. One switch, `explorer.enabled` (Settings > Files), decides whether Bruma's explorer is used: on, Win+E,
the folders other programs open ("Show in folder") and the Open and Save dialogs are all Bruma's; off, all of it goes back to Windows. It is
Behavior follows Filey; the look is Bruma's own.

- Tabs (`Ctrl+T` duplicates, `Ctrl+W` closes, drag to reorder, middle click closes), back/forward/up,
  a breadcrumb address bar (`Ctrl+L`, type or paste a path; `~` and `%VAR%` work).
- Details list (click a header to sort) or an icon grid with thumbnails (`Ctrl+1` / `Ctrl+2`).
- Keyboard first: arrows, Home/End, PgUp/PgDn, Shift range, Ctrl toggle, `Ctrl+A`, type to jump to a
  name, `Ctrl+F` fuzzy filter for the folder, Enter opens. Rubber band and draggable scrollbar with the mouse.
- The list follows the folder on disk. Tabs, sort, view and hidden-files choice come back after a
  restart (`%APPDATA%\Bruma\explorer-session.txt`). See ADR 0021.
- File operations: `Ctrl+C` / `Ctrl+X` / `Ctrl+V` (also with Explorer and other apps), `Delete` to the
  Recycle Bin, `Shift+Delete` for good (asks first), `F2` renames in place, `Ctrl+Shift+N` new folder,
  `Ctrl+Alt+N` new file, `Ctrl+Z` undoes (a delete too, from the Recycle Bin). Drag and drop moves or
  copies (`Ctrl` copies, hovering a folder opens it) and the right-click menu is the shell's own. Drive
  roots, the Windows folder and your profile are never moved, renamed or deleted. See ADR 0022.
- The Recycle Bin is in the sidebar: right click to restore items or empty it.

## Windows taskbar

While Bruma runs, Explorer's taskbar is hidden and kept hidden: it does not come back with the
Win key, a notification or a display change, it reserves no space, and autohide and the
secondary-monitor taskbars are switched off. Everything is put back when Bruma exits, and also if
it is killed (BrumaGuard, or the next start). See ADR 0019.

## Dock

A pill at the bottom of the screen with the apps you pinned and the ones that are open, a dot under
each one that runs. Click starts an app, brings it forward, or puts it away; right click pins it,
unpins it or closes it. It takes the bottom of the work area, so maximised windows stop above it.
Rest the pointer on a running app to see a live preview of each of its windows and pick one; an app
that plays media (Spotify) also shows its track and previous / play / next. Pins live in `dock.pinned`
in `settings.ini`; `dock.enabled=0` turns the Dock off.

## Settings

Win+I opens Bruma's settings window (`settings.win_i=0` gives the key back to Windows). Pages: General
(language, restore defaults), Appearance (system, light or dark theme), Bar (app name, desktop dots, the
icons of the right pill: show, hide, reorder, spacing; which Control Center modules), Island (the island as
a whole, its tabs, lyrics, notices and how long they stay), Dock (size, magnification, pinned only, previews),
Spotlight, Files (Win+E, folder handoff, Bruma's explorer in Open and Save dialogs and which programs get
it) and Screenshots. Most changes apply at once; the ones that say so need a restart. "Restore" puts every
option back to its default and keeps your pins, tray choices and credentials.

The language is "system" by default and falls back to English; English, Spanish, French, German,
Brazilian Portuguese, Italian, Japanese, Simplified Chinese, Korean and Russian are included. A new one is a
file in `src/core/lang/` and a line in `registry.cpp`; a test fails when it misses a text. Design notes:
`docs/adr/0024-settings-window-theme-and-languages.md`.

## Install and updates

Download `Bruma-Setup-<version>.exe` from the latest release and run it: it is a single file with
everything inside, and opens a setup wizard (Welcome, Options, Installing, Done). It installs Bruma
for the current user, with no admin rights, to `%LOCALAPPDATA%\Programs\Bruma`: it adds a Start menu
shortcut, starts Bruma at sign-in (an option) and registers an uninstall entry (Settings > Apps) that
opens the same wizard. Run it again on an installed Bruma to update or uninstall. Bruma looks for a newer release on GitHub 90
seconds after it starts and every 6 hours (`updates.check=0` turns it off); when there is one,
open Spotlight and choose "Update Bruma to <version>". The installer downloads the zip, checks it
against the SHA-256 that GitHub publishes for the asset (no checksum, or a mismatch, installs
nothing), closes Bruma, replaces the files (a failed copy restores the old ones) and starts the new
version. `BrumaSetup.exe --uninstall` (the copy Bruma installs) removes it and keeps your settings.
`--silent` runs without a window, `--no-autostart` and `--no-explorer` set the two matching options,
and `--preview <folder>` draws every wizard page as a PNG without installing anything.

Work happens on `dev`, the permanent branch. To publish: raise `project(Bruma VERSION x.y.z)` in `CMakeLists.txt` on `dev`, then merge `dev` into `main`. The
`release` workflow (`.github/workflows/release.yml`) builds, tests and packages it, then creates the
release `vx.y.z` with `Bruma-x.y.z.zip` (what the updater downloads) and `Bruma-Setup-x.y.z.exe` (the
single-file installer: `BrumaSetup.exe` with the zip appended; the first install). A version that already has a release is skipped. To publish by hand instead, run
`tools\publish.ps1 -Build` (`-DryRun` shows what would go out). See ADR 0018.

## Docs

- `docs/adr/` architecture decision records
- `odd/tasks/` feature documents

## License

Bruma is source-available under the [PolyForm Noncommercial License 1.0.0](LICENSE): you may read, use and modify it for noncommercial purposes. Any commercial use needs the author's permission.

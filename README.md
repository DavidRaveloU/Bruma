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
`%APPDATA%\Bruma\spotlight-usage.txt`. `spotlight.win_key=0` in the settings leaves the Win
key alone.

## Docs

- `docs/adr/` architecture decision records
- `odd/tasks/` feature documents

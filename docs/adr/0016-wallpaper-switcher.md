# ADR 0016: Wallpaper switcher in the island

Status: accepted

## Context

The island hosts one widget per tab (music, timers, weather, clipboard). Changing the
wallpaper means opening Settings; a grid of the user's own images, one click away, fits the
island better than another window.

## Decision

A fifth tab, `WallpaperPage`, shows the images of a folder as 16:9 thumbnails, six to a
page (two columns, three rows), with arrows to page through a bigger folder. A click on a
thumbnail makes it the wallpaper of every screen through `IDesktopWallpaper`, which keeps
the fit the user already chose. The one Windows shows now is outlined in the accent colour,
and the line under the grid names it, or the one under the pointer.

- **Folder.** `Pictures\Wallpapers` when it exists, otherwise `Pictures`; `wallpaper.dir` in
  `settings.ini` overrides it. Read again every time the island opens. Not recursive.
  Formats: jpg, jpeg, jfif, png, bmp, tif, tiff (`core::IsWallpaperFile`).
- **Thumbnails.** Decoded with WIC on a worker thread (`platform::Wallpapers`), scaled to
  cover 320x180 and cropped from the middle (`core::ComputeFillCrop`), cached up to 96. The
  page asks only for the six it shows; a tile is plain until its thumbnail lands.
- **Layering.** The geometry (`ui::ComputeWallpaperLayout`) and the paging rules
  (`core/wallpaper.h`) are pure and tested; the page only paints and reacts.

## Left out

A slideshow on a timer, a different wallpaper per screen, choosing the fit, downloading
images, and a folder picker. The last waits for the settings window.

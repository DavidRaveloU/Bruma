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

## Docs

- `docs/adr/` architecture decision records
- `odd/tasks/` feature documents

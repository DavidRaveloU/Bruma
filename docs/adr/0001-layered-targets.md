# ADR 0001 — Layered static libraries

Status: accepted

## Context

The first slice put bootstrap, appbar integration, window lifecycle and painting in one
translation unit with a single executable target. Nothing prevented the drawing code from
calling `CreateWindowExW`, and geometry lived inside a 150-line paint function, so it could
not be tested without a GPU.

## Decision

Split the code into static libraries with a one-way dependency chain:

    core <- platform <- gfx <- ui <- shell <- app

`bruma_ui` does not link `bruma_platform`, so UI code physically cannot create windows.
`bruma_gfx` does not link `bruma_ui`, so the renderer cannot grow widgets.

Geometry is pure math in `ui/layout.cpp` and is covered by `bruma_tests`, which links only
`bruma_ui` and never creates a device.

## Consequences

- Layer violations fail at link time instead of in review.
- Layout is testable in milliseconds without a window or a GPU.
- Adding a layer costs one CMake target; adding a feature does not cost a new project.

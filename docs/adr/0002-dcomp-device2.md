# ADR 0002 — DCompositionCreateDevice2 for Direct2D interop

Status: accepted

## Context

The bar renders with per-pixel alpha on a `WS_EX_NOREDIRECTIONBITMAP` window using an
`IDCompositionSurface`. The first implementation created the composition device with
`DCompositionCreateDevice(IDXGIDevice*)` and every `IDCompositionSurface::BeginDraw` call
returned `0x80070057` (E_INVALIDARG).

## Decision

Create the composition device with `DCompositionCreateDevice2(ID2D1Device*, ...)`, passing the
same `ID2D1Device` the renderer uses. Keep the `IDXGIDevice` variant only as a fallback.

## Consequences

- `BeginDraw(..., __uuidof(ID2D1DeviceContext), ...)` succeeds and returns a context targeted
  at the surface.
- Passing `nullptr` as the update rect is valid; the rect was never the problem.
- Every new composition surface in this project must share that single `ID2D1Device`.

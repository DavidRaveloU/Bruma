# ADR 0003 — Motion: seams now, springs later

Status: accepted

## Context

The bar's panels will need motion: hover feedback, a dynamic island that expands, a
control centre that slides. DirectComposition offers `IDCompositionAnimation` on visual
transforms and opacity, evaluated on the composition thread without a repaint.

The tempting plan is "add animations at the end". The problem is what code looks like by
then if nobody planned for it: a single root visual whose content is repainted to fake
movement. At that point the options are a 60 Hz repaint loop (expensive and jank-prone) or
restructuring every panel.

## Decision

Motion is a **final pass**, but its seams are built from the first panel:

1. Every animatable element is its own `IDCompositionVisual`. `gfx::Surface` already creates
   one per window, so panels satisfy this for free.
2. State changes repaint content; movement uses transforms. A panel must never animate by
   redrawing itself at frame rate.
3. No panel may bake its own transform or timeline. When motion lands, it is attached to the
   visual from outside.
4. A frame clock is added when the first spring-driven transition is implemented, not before.

## Consequences

- Adding motion later costs one transform object plus a timeline per element, not a rewrite.
- Every new panel inherits the constraint automatically because it is built on `gfx::Surface`.
- Until then, panels are static. Static is correct; a janky approximation is not.

## Update: the standard panel motion

Panels no longer stay static. `shell::PanelMotion` is the one implementation of the
standard: a 180 ms fade and a scale from 96% on open, 150 ms on close (the `motion`
tokens in `ui/theme.h`), run by the compositor, anchored at the point along the panel's
width where its icon sits (`PanelMotion::PivotFor`). Every bar panel owns one and calls
it at the same four points: Show (size and paint while hidden, `Prepare`, show, `Open`),
Hide (`Close`, hiding at once only when it says nothing animates), `WM_TIMER`
(`OnTimer`) and nothing else. A new panel gets the standard by following that sequence.
With Windows' animation effects off, everything happens at once, as before.

Left out on purpose: the island and the toast banner, which have their own, longer
motion tokens, and the network panel while a form is open (closing a form resizes the
window, which must not show over a fade, so that close stays immediate).

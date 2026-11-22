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

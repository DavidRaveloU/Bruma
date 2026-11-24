# ADR 0005 — Panels open on click, not hover

Status: accepted

## Context

Volume, network and the future control centre opened on hover with a 200 ms delay and a
"bridge" region so the pointer could travel from the icon into the panel. That worked for a
read-only panel, but it fought the password field:

- Hover must never steal focus; a text field requires focus.
- The panel closed when the pointer left, so an activated panel closed itself mid-typing.
- Every panel carried a bridge rect, a show timer and a hide check on the 250 ms timer.

## Decision

1. Panels open **on click** on their icon, and only on click.
2. An open panel **activates** and stays open until it loses activation (click outside) or
   Escape. Windows' own flyouts behave this way, and activation gives click-away for free.
3. Clicking the icon of an open panel closes it.
4. The volume icon no longer toggles mute. Mute becomes a button **inside** the panel, next
   to the slider, so a destructive-ish action is never one stray click away.
5. The hover machinery is deleted: no show timers, no bridge rects, no travel tolerance.

## Consequences

- One interaction model for all panels; no per-panel special cases.
- The password form needs no activation arming: the panel is already foreground.
- Hover remains inside a panel (row highlight), where it is only visual feedback.
- A click on the bar costs one activation; the previously focused window loses focus. This
  is expected for a flyout and matches the platform.

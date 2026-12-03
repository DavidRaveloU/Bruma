# Bruma settings previews

Objective: Settings > Control Center, Island and Dock each show a live preview of what they configure, like the one Settings > Bar already has.
Branch: feat/explorer-ops (nothing is pushed). Test runner: `build/windows-x64/Release/bruma_tests.exe`.

## Specs
S1. "Vamos a hacer lo mismo que hicimos para la bar, pero para las otras pestañas de settings. Por ejemplo, control center. La idea es mostrarle una vista al usuario justo como hicimos en el "Bar". Lo mismo para island, para dock. Spotlight y Files supongo que no hace falta"
S2. Pages: Control Center, Island, Dock get a preview at the top of the page; Spotlight and Files get none.
S3. The preview follows the settings live (each toggle or slider changes it at once) and uses the current theme, accent and corners, like `PaintBarPreview` does for the Bar.
S4. Assumption: the Dock and Island steps of the first-run tour already draw previews; reuse that drawing code instead of writing it twice.

## Tasks
- T1 (S1-S4) preview painters for Control Center, Island and Dock, a shared preview area on those pages, strings, tests where logic is pure, live check. Route: delegated writer (context backstop). Commit: pending (built, tests green, live-checked).

## Log
L1 (2026-11-29, user): "Ahora sí, con every programs si funciona. Haz que sea por defecto, aunque aún así todavia no te he dicho de crear la configuracion por defecto, para ello yo dejeré mi configuracion y cuando te diga, la estableces como por defecto. Pero Aún no. Vamos a hacer lo mismo que hicimos para la bar, pero para las otras pestañas de settings. Por ejemplo, control center. La idea es mostrarle una vista al usuario justo como hicimos en el "Bar". Lo mismo para island, para dock. Spotlight y Files supongo que no hace falta"

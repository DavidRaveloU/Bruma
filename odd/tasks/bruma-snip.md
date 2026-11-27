# Bruma screenshot tool (Win+Shift+S)

Objective: Bruma's own screenshot tool replaces the Windows one on Win+Shift+S, inspired by WacOS (`WacOS/src/captura/main.cpp`, hook in `WacOS/src/shell/main.cpp:306`).
Branch: main (local commits, no push). Delivery: work-unit commits. Runner: `build/windows-x64/Release/bruma_tests.exe`.
Process model: one shell process, features as modules (ADR 0017, `docs/adr/0017-process-model.md`).

## Specs

- S1. Pressing Win+Shift+S opens Bruma's own capture, and the Windows one never appears: "ya que no aparece el de windows, sino el propio".
- S2. Inspired by WacOS: the screen is frozen at the instant of the shortcut and the overlay shows that picture with a crosshair, a dim and a bar.
- S3. First version (assumption, recommended to the user and not objected to): a mode bar with region, window and full screen; the result goes to the clipboard and to `Pictures\Screenshots` as PNG; a floating thumbnail shows when it is done. Timer, options and a configurable destination come later.
- S4. Process model decided by the assistant "en base a rendimiento, estabilidad y funcionalidad": see ADR 0017. The keyboard hook runs on its own high-priority thread and only looks up a table and posts a message; the overlay runs on its own UI thread.
- S5. The same hotkey service serves the dock and the launcher that come later: "vamos a hacer además de esto mas cosas, como un dock de aplicaciones, un spotlight, etc. La idea es que todo esté bien creado".
- S6. Coordinates in physical pixels; several monitors and high DPI come out right.

## Tasks

- [x] T1 (S1, S4, S5) Hotkey service: `core/hotkey` state machine (tested) + `platform/hotkeys` hook thread. Swallows Win+Shift+S, neutralises the Start menu on Win release, recovers from a lost Win release. Route: inline. Done: 2603f76..HEAD; live: synthetic Win+Shift+S fired id 1, no Snipping UI, no Start menu.
- [x] T2 (S2, S6) `platform/screen_capture`: the virtual desktop as one BGRA picture at the instant of the call. Route: inline. Done: live, a drag captured exactly the selected size from the frozen frame.
- [x] T3 (S2, S6) Overlay and region selection: `core/snip_geometry` (tested) + overlay windows on their own UI thread. Route: inline. Done: 267639 checks green; overlay shows dim, lifted selection and size label.
- [x] T4 (S3) Window pick and the mode bar. Route: inline. Done: live, W then click captured a real window (1389x911); Region/Window/Screen bar; Esc and right click cancel.
- [x] T5 (S3) Delivery: clipboard, PNG in `Pictures\Screenshots`, file naming (pure, tested). Route: inline. Done: live, PNG in Pictures\Screenshots and the same picture on the clipboard; Ctrl keeps it off the disk.
- [x] T6 (S3) Floating thumbnail. Route: inline. Done: live, thumbnail at the work-area corner, fades in and out, click opens the file.
- [x] T7 Docs and settings keys (`snip.*`). Route: inline. Done: README and settings keys `snip.intercept`, `snip.save`, `snip.thumbnail`.

## Log

- L1 (2026-11-27) User: "Vale, creo que hemos terminado con el bar. Vamos ahora con la herramienta de recortes. Vamos a inspirarnos bastante en wacos, inclcuso mirar cono intercepta el atajo de win+shift+s ya que no aparece el de windows, sino el propio"
- L2 (2026-11-27) User: "Vale, debes tener en cuenta que vamos a hacer además de esto mas cosas, como un dock de aplicaciones, un spotlight, etc. La idea es que todo esté bien creado. No sé si separar todo como apps independientes es lo mejor o si hacer que sea un solo proceso. Esa decición la tomas tú en base a rendimiento, estabilidad y funcionalidad"
- L3 Decision: one shell process with seams, ADR 0017. WacOS findings: it hooks `WH_KEYBOARD_LL` on a high-priority thread, swallows the key, injects a mute key (0xE8) so Windows does not open Start on Win release, and re-checks `GetAsyncKeyState` when a Win release is lost (its issue #60). `RegisterHotKey` cannot take Win+Shift+S from Windows.

# Bruma Spotlight shortcut

Objective: let the user turn Spotlight off, and choose its shortcut, with the Windows key as the only way to open it with a single key.
Branch: feat/explorer-ops (the user works on a branch so no release is published by accident; nothing is pushed). Test runner: `build/windows-x64/Release/bruma_tests.exe`.

## Specs
S1. "1. Que se pueda desactivar el spotlight por completo."
S2. "2. Que se pueda establecer una cambinacion de tecla establecida por el usuario, que por defecto sea alt+space, debe ser control, alt o win + una tecla, no puede ser solamente una tecla."
S3. "3. En base al punto 2 para que sea posible usar esa combinacion, la opcion de "Open with the windows key" debe estar desactivada, en caso de que esté activada, entonces la opcion del punto 2 estará desactivada. Eso quiere decir que la única forma de que se acepte únicamente una tecla para abrir el spotlight sea que esté la opcion "Open with the windows key""
S4. Assumption (the user did not say): `spotlight.win_key` keeps its current default (on), so the combination is stored as Alt+Space but inactive until the Windows-key option is turned off; the user said defaults will be set in a later step.

## Tasks
- T1 (S1-S4) settings keys, chord parse/format in core with tests, a hotkey-capture row in the settings window, wiring in main.cpp, strings in 9 languages. Route: delegated writer (context backstop). Commit: see git log (feat(spotlight)).

## Log
L1 (2026-11-29, user): "Quiero que establezcamos primero la configuracion de bruma por defecto, pero antes de eso, vamos a hacer que el spotlight se pueda cambiar la asignación de tecla, actualmente es con win, pero quiero que demos la posibilidad al usuario de lo siguiente: 1. Que se pueda desactivar el spotlight por completo. 2. Que se pueda establecer una cambinacion de tecla establecida por el usuario, que por defecto sea alt+space, debe ser control, alt o win + una tecla, no puede ser solamente una tecla. 3. En base al punto 2 para que sea posible usar esa combinacion, la opcion de "Open with the windows key" debe estar desactivada, en caso de que esté activada, entonces la opcion del punto 2 estará desactivada. Eso quiere decir que la única forma de que se acepte únicamente una tecla para abrir el spotlight sea que esté la opcion "Open with the windows key""

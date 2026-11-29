# Bruma first-run tour

Objective: a wizard shown on Bruma's first launch where the user customises the shell with live visual previews, or skips it and keeps the defaults.
Branch: feat/explorer-ops (continues the work in place). Delivery: ask-on-risk. Test runner: `build/windows-x64/Release/bruma_tests.exe`.

## Specs
S1. "vamos a hacer la guia de instalación. Cual es la idea: hacer un tour donde el usuario pueda personalizar el set, la idea es que se haga con visuales, por ejemplo, un wizard donde se mostrará por ejemplo la bar. Ahí podrá decidir si la quiere activar o no. Qué configuraciones tendrá, etc."
S2. "El usuario podrá saltar esa guia y entonces se le aplicará las opciones predeterminadas" — skipping writes nothing, so every setting keeps its schema default.
S3. Decision (user: "Dale con la A"): the tour lives inside Bruma and opens on the first launch; it is not part of the installer (`src/setup`).
S4. Steps (agreed plan): 1 welcome with a "skip and use the defaults" button; 2 bar (preview and the icons it shows; the bar has no on/off key, so none is offered); 3 dock (preview, `dock.enabled`, size, magnification); 4 island (preview, `island.enabled`, its pages); 5 Spotlight and Explorer (`spotlight.win_key`, `explorer.win_e`); 6 appearance (`appearance.theme`, `appearance.accent`, `appearance.corners`, `appearance.surfaces`, with the preview changing live); 7 `startup.run` and a summary with "Finish".
S5. A `tour.done` setting marks it finished (set by both Finish and Skip) so it never opens again by itself; Settings > General gets a button to open the tour again.
S6. Every change goes through `SettingsStore::Change`, the same as the settings window, so the running shell applies it at once.

## Tasks
- T1 (S1-S6) tour window, steps, previews, setting, strings in 9 languages, tests, live check. Route: delegated writer (context backstop, parent over ~150k tokens). Commit: see git log (feat(tour)).

## Log
L1 (2026-11-29, user): "Vale, vamos a hacer la guia de instalación. Cual es la idea: hacer un tour donde el usuario pueda personalizar el set, la idea es que se haga con visuales, por ejemplo, un wizard donde se mostrará por ejemplo la bar. Ahí podrá decidir si la quiere activar o no. Qué configuraciones tendrá, etc. El usuario podrá saltar esa guia y entonces se le aplicará las opciones predeterminadas"
L2 (2026-11-29, user): "Dale con la A"

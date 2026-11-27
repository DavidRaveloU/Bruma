# Bruma Spotlight

Objective: a Spotlight-style launcher opened by tapping the Win key (Windows' Start search never appears). Branch: current. Delivery: work-unit commits, no push. Runner: `build/windows-x64/Release/bruma_tests.exe`. ADR 0017 (own UI thread, small surface).

## Specs

- S1: "creo que lo mejor será interceptar la tecla win para que se abra el spotlight y no el windows search". A tap of Win (pressed and released with nothing in between) opens Bruma's Spotlight; the Start menu does not open. Win combinations (Win+E, Win+Shift+S...) keep working. `spotlight.win_key=0` gives the Win key back.
- S2: Spotlight is a search field with a result list: installed apps first, then a calculator and "Search the web". Typing narrows the list at once; Enter opens the selected result; Up/Down select; Esc clears then closes.
- S3: Matching ignores case and accents; the start of the name beats the start of a word beats initials beats any part. Apps opened often rank higher (usage learned, stored on disk).
- S4: Own UI thread, window released on close, no work while closed except the app index. A tap of Win while it is open closes it.
- S5 (assumption): files, settings pages and web suggestions of WacOS are out of the first version; they come after.

## Tasks

- [x] T1 (S1) Bare-Win tap in `core/hotkey` (tested) and the hook; `spotlight.win_key` setting. Route: inline. Done: live, a Win tap fired the shortcut and Start did not take the foreground.
- [x] T2 (S3) `core/spotlight_match`: normalisation, scoring, ranking, usage bonus (pure, tested). Route: inline. Done: tests.
- [x] T3 (S2) `core/calc`: the calculator (pure, tested). Route: inline. Done: tests.
- [ ] T4 (S2) `platform/app_index`: installed apps (name, id, icon) and launching. Route: inline.
- [ ] T5 (S2, S4) `shell/spotlight`: window, text field, list, keys, launch. Route: inline.
- [ ] T6 Wiring, README, ADR note. Route: inline.

## Log

L1 (2026-11-27): "Dale, vamos con el spotlight entonces. Creo que lo mejor será interceptar la tecla win para que se abra el spotlight y no el windows search"

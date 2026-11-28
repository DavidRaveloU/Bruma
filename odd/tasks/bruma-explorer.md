# Bruma file explorer
Objective: a fast, keyboard-first, very flexible file manager inside Bruma, with Filey's behavior, WacOS's structure and Bruma's own look.
Branch: feat/explorer (work-unit commits). Delivery: ask-on-risk. Runner: build/windows-x64/Release/bruma_tests.exe + live PowerShell checks. Plan: C:\Users\David\.claude\plans\mighty-giggling-cocke.md

## Specs
S1. "Tomaremos como referencia totalmente el de wacos. Obviamente sin el aspecto de macos. Quiero que sea superflexible y bueno."
S2. "te subiré un proyecto que replica el file pilo, vamos a tomar todo de ahí, pero no vamos a hacerlo tan idéntico visualmente, pero el funcionamiento y comportamiento si lo harémos igual." (Filey at C:\Users\David\Projects\Shell\Filey; behavior spec: Source/Program/Commands.txt and Source/Tests/Browsing.c.)
S3. Decision (user, "Núcleo primero"): three shippable phases. Phase 1 browsing, Phase 2 operations, Phase 3 power features.
S4. Phase 1 (read-only): own window with tabs, back/forward/up, breadcrumb address bar, sidebar (favorites, This PC and drives, known folders), details list with sortable columns and an icon grid with thumbnails, status bar; history, per-tab state, type-to-find, fuzzy per-folder filter, hidden-files toggle, keyboard and mouse selection (rubber band), live updates, session restore, open files and folders.
S5. The explorer is part of `Bruma.exe` (ADR 0017), same pattern as Spotlight: own UI thread, own `gfx::Device`. No new exe, so kPayload, package.ps1 and CloseBruma stay unchanged.
S6. Layers `core <- platform <- gfx <- ui <- shell <- app`; pure logic in `core`/`ui` with tests; layout in DIPs with a sweep test; code, comments and UI copy in English.

## Tasks
| ID | Spec | Route | Status | Evidence |
|----|------|-------|--------|----------|
| T0 | S6 | inline | partial | ui/list_layout + sweep test done (this commit); ui/text and glyphs move to T4, where the window first needs them |
| T1 | S4 | inline | done | fs_list (7c58682), nav_history + selection (1d4e3cf), text_edit (this commit); 274021 checks, 0 failures; text_edit written before its test (no RED observed) |
| T2 | S4 | inline | partial | fs_enumerate, fs_watch, known_folders done with scratch-dir tests (this commit); file_icons deferred to T5 where the grid needs it |
| T3 | S4, S6 | inline | done | explorer_layout (floating cards, own look, sweep 320-4096 DIP), explorer_tabs, explorer_commands (this commit); 281534 checks, 0 failures; written before tests, no RED observed |
| T4 | S4, S5 | inline | done | shell/explorer + Win+E in main.cpp (this commit); live-verified by PrintWindow: browse, type-to-find, Enter, new tab, address bar, fuzzy filter. Window must not use WS_EX_NOREDIRECTIONBITMAP with a native frame (invisible). |
| T5 | S4 | inline | pending | tabs, icon grid, sort, type-to-find, filter, session |
| T6 | S4 | inline | pending | ADR 0021, README, DPI pass, independent verifier |

## Log
L1 (2026-11-27): "Ahora pasarémos al explorador de archivos. Tomaremos como referencia totalmente el de wacos. Obviamente sin el aspecto de macos. Quiero que sea superflexible y bueno. De hecho, voy a hacer una cosa. Te subiré un proyecto que replica el file pilo, vamos a tomar todo de ahí, pero no vamos a hacerlo tan idéntico visualmente, pero el funcionamiento y comportamiento si lo harémos igual. Ahí te subí la carpeta, se llama Filey. Usa la skill de plan para llevar a cabo la creación de nuestro file explorer"
L2 (2026-11-27): "Núcleo primero (Recomendada)" (phased delivery: core browsing first).
L3 (2026-11-27): plan approved (ExitPlanMode).

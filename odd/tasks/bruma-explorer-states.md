# Explorer states and default handler

Objective: a "choose" state of the explorer (open, save, pick a folder), used by Bruma's replacement of the system Open/Save dialogs, plus folders opened by other programs landing in Bruma's explorer.
Branch: feat/explorer-ops. Delivery: ask-on-risk, no push. Test runner: `build/windows-x64/Release/bruma_tests.exe` (pure logic only; UI checked live).

## Specs
- S1. "existe otro estado que es cuando se busca un archivo/carpeta, cuando se guarda un archivo, etc." The explorer has a choose state: Open (one or many files), Folder, Save (name field, overwrite confirmation).
- S2. "para eso se debe sustituir el file explorer que esté por defecto, el que toma windows; ya sea el propio de windows o cualquier otro como file pilot. Creo que eso lo maneja ya Wacos". Open/Save dialogs of other programs and folders opened by other programs use Bruma's explorer; Win+E already does.
- S3. Reversible, current user only (HKCU), opt-in, never touches other users or HKLM. Behavior copied from WacOS (`src/dialogo`, `src/shell/pastas.cpp`), the look stays Bruma's.
- S4. The choose state is the normal explorer with a footer: file name (save), file type filter, accept and cancel. Compact like the rest.

## Tasks
- T1. [done 9aa371a] core: choose request, filter parsing and matching, default extension, argument/result protocol + tests (S1, inline)
- T2. [done db00183] explorer choose state UI (S1, S4, inline)
- T3. [done db00183] `Bruma.exe --choose` mode: runs only the explorer, writes the result file (S1, S2, inline)
- T4. [done c1a9604] folders opened by other programs land in Bruma's explorer (S2, S3, inline)
- T5. [done] Open/Save dialog replacement: in-proc COM DLL, enable/disable scripts, setting (S2, S3, inline)
- T6. [done] installer payload, docs, ADR (S3, inline)

## Log
- L1 (2026-11-28): "Ya tenemos el estado normal de explorador hecho, pero existe otro estado que es cuando se busca un archivo/carpeta, cuando se guarda un archivo, etc. Por otro lado. para eso se debe sustituir el file explorer que esté por defecto, el que toma windows; ya sea el propio de windows o cualquier otro como file pilot. Creo que eso lo maneja ya Wacos" then "Dale con todo".
- Route: all tasks inline (no writer trigger: one coupled feature). Engram mirror pending.
- T4 live: `explorer.exe /select,<file>` opened the folder in Bruma with the file selected, no Explorer window left.
- T5 live: Notepad Ctrl+O showed Bruma's chooser above Notepad with the text filter; Esc cancelled and Notepad kept responding; `--dialogs-off` removed both HKCU keys. Not verified: Save, multi-select, 32-bit programs, programs other than Notepad, an uninstall with the DLL loaded.
- Risk: items 2, 3, 5 (HKCU COM registration, code loaded into other programs, installer payload). Independent verifier not run.

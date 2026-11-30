# 0023. Explorer choose state and replacing the system dialogs

## Status
Accepted.

## Context
The explorer only browses. Other programs still show Windows' Open/Save dialogs and open folders in Windows Explorer ("Show in folder", `explorer.exe /select`).

## Decision
- **Choose state.** The same explorer window with a footer (file name for Save, file type filter, accept, cancel). `core/explorer_choose` holds the pure rules (patterns, valid names, default extension, request/answer text) and is tested. `Bruma.exe --choose <request> <answer>` runs only the explorer in that state and exits 0 (chosen), 1 (cancelled) or 2 (bad call).
- **Folder verb.** Programs that ask Windows to open a folder path (a browser's "Show in folder", `start <folder>`, anything calling ShellExecute) create no Explorer window, so the watcher below never sees them: they run the `open` verb of the `Directory` and `Drive` classes, which a file manager such as File Pilot owns per user. While `explorer.take_folders` is on, `platform/folder_verb` writes `Bruma.exe --open "%1"` to `HKCU\Software\Classes\{Directory,Drive}\shell\open\command` (current user only) and saves what was there under `HKCU\Software\Bruma\FolderVerb`. A normal exit, or turning the setting off, writes the saved command back (or deletes the key when there was none). `--open` hands the folder to the running Bruma through `WM_COPYDATA` (no Explorer window is created, so nothing flashes); when Bruma is not running (it crashed) it runs the saved command instead, so a folder still opens. `SHOpenFolderAndSelectItems` (a browser's "Show in folder") then waits about 20 s for an Explorer window that never comes and fails, and the browser handles one such call at a time, so a second click can take up to 20 s to arrive. A window already open on the folder is brought to the front instead of opening a duplicate (`--open` first allows Bruma to take the foreground). The file to select is not passed to a verb, so it is not selected. Ending the wait would need Bruma to register a window with `IShellWindows`; not done. A verb that uses `DelegateExecute` is left alone. Verified with `start <folder>`, a normal exit and a killed Bruma.
- **Folders.** `platform/folder_handoff` watches new `CabinetWClass` windows (WinEvent hook, no registry), hides each, reads its folder and selection through IShellWindows, opens it in Bruma and closes it. Non file system folders (This PC, Recycle Bin, Control Panel) and windows that cannot be read within 3 seconds are shown again. Shift keeps Explorer. `explorer.take_folders=0` turns it off. "Open in Windows Explorer" lets one through.
- **Dialogs.** `BrumaDialog.dll` is registered in HKCU as the server of the FileOpenDialog and FileSaveDialog classes (`platform/dialog_hook`). It wraps the original dialog, forwards every call and replaces only `Show`, which runs `Bruma.exe --choose` and answers `GetResult(s)` from the file. Only programs in `%APPDATA%\Bruma\dialog-programs.txt` get it (`*` for all, `-name.exe` to leave one out); everyone else receives the original straight. Shift on a dialog, or a missing or failing Bruma, shows the original.
- **Switch.** `BrumaSetup.exe --dialogs-on` / `--dialogs-off`. Off removes only entries that still point at Bruma's DLL. Uninstall turns it off first so no program is left pointing at a deleted DLL.

## Consequences
- Current user only: no HKLM, no administrator, no other user.
- 64-bit programs only. A 32-bit program reads `WOW6432Node` and keeps the system dialog.
- The old `GetOpenFileName` API does not go through these classes and is not replaced.
- A program that has the DLL loaded keeps it locked: an update renames it to `.old`, an uninstall leaves it for the folder removal.
- The DLL is loaded into other programs: its failure modes are covered by always falling back to the original dialog.
- A chooser that shows no window for 20 s, or whose window does not answer a probe message for 8 s, is ended and the program gets the original dialog (verified by freezing the chooser process). A user who just leaves the dialog open is not affected: an answering window never times out.
- The list a new install gets is "*" (every program). Checked with the list on "*" on 2026-11-29: Notepad++, Brave, Chrome, Firefox and a .NET `OpenFileDialog` showed Bruma's dialog and the program stayed responsive. WinRAR keeps the system dialog (it uses the legacy `GetOpenFileName` path the DLL does not replace) and Word was not reached from a script, so both are unverified. Programs that fail go on the list as `-name.exe`.
- Verified with Notepad, Notepad++, PowerShell 7 (folder pick), VS Code and a Chromium browser. An uninstall while a program has the DLL loaded exits 0, removes the registry entries and leaves only that DLL in the folder.

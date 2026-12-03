# Installer wizard

## Goal
Replace the MessageBox plus progress window of `BrumaSetup.exe` with a real setup wizard, modelled on WacOS's `src/setup/main.cpp` (structure and behavior), drawn in Bruma's own look.

## Scope
- Same single-file `Bruma-Setup-x.y.z.exe` (embedded release zip); same payload and per-user install to `%LOCALAPPDATA%\Programs\Bruma`, no admin.
- Wizard window drawn with Direct2D/DirectWrite: sidebar with the steps, content panel, Back/Continue buttons. Follows the Windows light/dark theme, uses Bruma's palette and font.
- Flows:
  - Fresh install: Welcome, Options, Installing, Done.
  - Already installed: Update or Uninstall (Update goes straight to Installing). Opened from Settings > Apps it shows the uninstall flow.
- Options page: start with Windows, use Bruma's file explorer (`explorer.enabled`), open Bruma when finished. No folder picker.
- Native only: `IShellLink` shortcut, Installed apps entry (HKCU Uninstall key, already present), `install.log` next to the install.
- `--preview <dir>`: renders every page to PNG (light and dark) without installing, for visual checks.
- Existing CLI stays working: `--silent`, `--update`, `--uninstall`, `--dir`, `--no-system`, `--no-launch`, `--source`, `--zip/--sha256`, `--force`, `--dialogs-on/off`. Silent runs never open the wizard.

## Out of scope
Folder choice, component selection, admin/all-users install, code signing, translations of the wizard (English only for now).

## Verification
Real install on this machine, not temp dirs: shortcut, Apps entry, autostart, update 0.2.1 to 0.2.2 over the installed copy, uninstall from Settings > Apps. Pages reviewed through `--preview`. Then release v0.2.2.

## Reference
`WacOS/src/setup/main.cpp` (1547 lines): wizard pages, flows, `--foto`, Installed-apps registration.

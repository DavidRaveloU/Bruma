# Bruma updates

Objective: detect a new Bruma release, update from inside the shell, and ship an own installer, the way WacOS does. Branch: current. Delivery: work-unit commits, no push. Runner: `build/windows-x64/Release/bruma_tests.exe`.

## Specs

- S1: "detecta cuando hay actualización, permite actualizar y tiene un instalador propio". Bruma checks GitHub releases of `DavidRaveloU/Bruma` (`releases/latest`) 90 s after start and every 6 h; `updates.check=0` turns it off.
- S2 (improves on WacOS): versions are compared as semver (`v0.2.0` > `0.1.0`); an older or equal tag is never an update. A prerelease or draft is ignored.
- S3: the user is told once per version, and can start the update from the shell (app menu "Software Update...").
- S4: `BrumaSetup.exe` installs per-user (no admin) to `%LOCALAPPDATA%\Programs\Bruma`, adds a Start menu shortcut, autostart, and an uninstall entry in HKCU; `--update` downloads the release zip, `--uninstall` removes it.
- S5 (improves on WacOS): the zip is checked against the SHA-256 GitHub publishes for the asset; with no digest, or a mismatch, nothing is installed. A failed copy restores the previous files.
- S6: the running Bruma is closed before files are replaced and started again after an update.
- S7: `tools/publish.ps1` builds `Bruma-<version>.zip` (Bruma, BrumaGuard, BrumaSetup, version.txt) and creates the release with `gh`.
- S8 (assumption): the version lives in `project(Bruma VERSION ...)` of CMakeLists and is compiled into every exe.

## Tasks

- [x] T1 (S2, S5) `core/version`, `core/release_info` (pure, tested): semver, release JSON, asset choice, digest.
- [x] T2 (S1, S3, S8) Version in the build; `platform/update_check` (WinHTTP + SHA-256); shell notice and app-menu entry.
- [ ] T3 (S4, S5, S6) `BrumaSetup.exe`: install, update, uninstall, rollback.
- [ ] T4 (S7) `tools/package.ps1`, `tools/publish.ps1`, README, ADR.

## Log

L1 (2026-11-27): "Listo, ahora vamos a hacer una cosa. Vamos a copiar el sistema de wacos para el tema de actualizaciones. Wacos hace algo increíble, detecta cuando hay actualización, permite actualizar y tiene un instalador propio"

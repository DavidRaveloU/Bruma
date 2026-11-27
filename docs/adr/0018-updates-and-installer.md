# ADR 0018: Updates and the installer

Status: accepted

## Context

Bruma is delivered as loose executables. A user needs to install it, learn that a newer version
exists, and move to it without redoing everything by hand. WacOS, the reference project, solved
this with a custom installer (`WacOSSetup.exe`), a background check against GitHub releases and an
update that downloads a zip and copies files over the install.

What WacOS left open, and Bruma changes: its tag is compared as text (a downgrade would count as an
update), the zip's checksum is skipped when GitHub gives none, a failed copy leaves a mixed
install, and the update does not start the shell again.

## Decision

- **Per-user install**, no admin: `%LOCALAPPDATA%\Programs\Bruma`, a Start menu shortcut, an
  `HKCU\...\Run` value for autostart and an `HKCU\...\Uninstall\Bruma` entry. No scheduled task.
- **One installer, `BrumaSetup.exe`**, a small Win32 program (`src/setup/main.cpp`) with three
  jobs: install the files beside it, `--update`, `--uninstall`. It ships in the zip and is
  installed with the rest, so an installed Bruma can always update itself.
- **Detection** in `platform/update_check`: `GET /repos/DavidRaveloU/Bruma/releases/latest`, 90 s
  after start and every 6 h on its own thread; a 404 or an unusable release is an answer, no answer
  is retried after 30 min. Versions are semver (`core/version`): a final, strictly newer tag is an
  update; older, equal, unreadable and prerelease tags are not.
- **Where it shows**: Spotlight. An available update is its first row, and "update" finds
  "Check for Updates". The bar's banner only presents Windows notifications, so it is not used.
- **Integrity**: the zip is checked against the `digest` GitHub adds to a release asset. A missing
  or mismatching digest installs nothing. The installer copies a fixed list of files, never what
  an archive holds. Only `https://github.com` download addresses are followed.
- **Replacing files**: Bruma is asked to close (`WM_CLOSE`), so its guard repairs the notification
  banners and leaves; what does not end in time is terminated. Only processes that run from the
  target folder are touched. Each file is renamed to `.old`, then copied; any failure restores
  every rename and removes every new file.
- **Version** lives in `project(Bruma VERSION ...)`; CMake compiles it into every exe and
  `tools/package.ps1` writes it to `version.txt` in the zip.
- **Publishing** is manual from the author's machine (`tools/publish.ps1`): zip, tag, `gh release
  create`. There is no CI release yet.

## Consequences

- The zip is not code-signed, so Windows SmartScreen may warn on first run.
- Updating runs the installer from the installed folder, so the running `BrumaSetup.exe` is
  renamed to `.old` and swept on the next run.
- A user data folder (`%APPDATA%\Bruma`) is never touched by uninstall.

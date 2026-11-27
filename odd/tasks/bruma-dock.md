# Bruma dock and Windows taskbar removal
Objective: replace the Windows taskbar with Bruma's own dock; the Windows taskbar must be gone from the screen.
Branch: main (work-unit commits). Delivery: ask-on-risk. Runner: build/windows-x64/Release/bruma_tests.exe + live PowerShell checks.

## Specs
S1. "La idea es que la taskbar de windows desaparezca por completo. No es que simplemente siga viviendo y que se baje su opacidad o cosas así, sino que de verdad no haya nada"
S2. Decision (user, option A): hide the Windows taskbar windows (`Shell_TrayWnd`, `Shell_SecondaryTrayWnd` of Explorer) and keep them hidden, as WacOS does. Bruma does not replace Explorer as the shell.
S3. While Bruma runs the taskbar leaves no visible trace and reserves no screen space: no hover reveal, no autohide strip, none on secondary monitors.
S4. Everything changed is put back when Bruma ends: clean exit, session end, crash or kill (BrumaGuard, `--repair-banners`, RunOnce), like the notification banners (ADR 0013).
S5. The dock is part of `Bruma.exe` (ADR 0017). If any feature adds a separate exe, update kPayload, tools/package.ps1 and CloseBruma (memory: bruma-installer-payload).
S6. Dock v1 (user, option A): pinned apps plus the apps that are open, each with a running indicator. Not in v1: folders, trash, recent apps (option B). The dock reserves its bottom edge with SPI_SETWORKAREA, never as an appbar (ADR 0019).

## Tasks
| ID | Spec | Route | Status | Evidence |
|----|------|-------|--------|----------|
| T1 | S1-S4 | inline | done | hidden after a forced show and the Win key; work area 1080 (was 1032); kill with autohide=1, mm=1 restored by BrumaGuard; clean exit restores; ADR 0019 |
| T2 | S6 | inline | done | dock v1: model + layout (18cd932), windows, work area, window and wiring (this commit); checked live: icons, running dots, hover, click minimise/restore, pin saved, clean exit gives the edge back |
| T3 | S7 | inline | done | dock look: glass, magnification, name label (369f789, f987bcb) |
| T4 | S8 | inline | done | hover previews per window; media controls through SMTC (thumbnail buttons of other apps cannot be read); checked live: two Notepad windows, close mark, pick, Spotify controls |

## Log
L1 (2026-11-27): "Vamos con el Dock. La idea es que la taskbar de windows desaparezca por completo. No es que simplemente siga viviendo y que se baje su opacidad o cosas así, sino que de verdad no haya nada"
L2 (2026-11-27): "La A" (hide and keep hidden; Bruma stays a shell on top of Explorer)
L3 (2026-11-27): "A" (dock v1 = pinned apps + open apps with running indicator)
L4 (2026-11-27): "vamos a mejorar el aspecto del dock, es que no sé, no se siente premium ... la idea es mostrar la preview de las ventanas separadas de una misma app ... al hacer hover sobre el icono me aparezca las dos preview y poder elegir cual mostrar, debe soportar botones nativos en caso de que tenga, por ejemplo spotify"

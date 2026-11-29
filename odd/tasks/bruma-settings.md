# Bruma: settings panel (Win+I), light theme, configurable components, languages
Branch: feat/explorer-ops. Delivery: auto-chain slices, no push. Test runner: build/windows-x64/Release/bruma_tests.exe (0 failures before every commit). Run unattended: the user is away for hours and asked for everything to be done without being told to continue.

## Specs
- S1: "un panel como el de wacos, se podrá abrir con win+i sustituyendo la hotkey para abrir settings de windows. Ahi se podrá configurar grandes cosas" (settings window in the app; Win+I opens it).
- S2: "super configurable ... en la bar, qué iconos quiere mostrar en la lado izquierdo, la distancias de esos iconos, podrá ordenarlos como quierda, podrá desactivar completamente la dynamic island, o podrá desativar ciertas pestañas de la dynamic island; dentro cada pestaña podrá configurar cosas, por ejemplo, en la del player, podrá desactivar el botón de lyrics; incluso estándo la dynamic island podrá modificar que no quiere lyrics, pero quiero que al expandirla si tener lyrics, podrá desativar la notificacion del portapapeles cuando esté calapsada, o el indicar de privacidad, podrá decidir si quiere la notificacion cuando se conecta un dispositivo o no".
- S3: "una configuracion predeterminada para cuando Bruma sea instalada y ... en la pestaña de \"General\" en el panel de settings, se pueda restablecer los valores" and "Ahí mismo en general podrá activar o desactivar lo que quiere usar; imagina que quiere usar la bar, pero no el dock porque prefiere el dock de otro programa".
- S4: "Hacer el modo claro de todos (bar, spotlight, dock, file explorer, todo). El usuario podrá elegir entre \"Usar el del sistem\", \"Claro\", \"Oscuro\"".
- S5: languages: chooser in the panel, system by default, English fallback, "al menos 8 idiomas traducidos correctamente, como si lo hubiese traducido microsoft para windows", easy to add (foundation done, see bruma-i18n.md); "no se te tiene que escapar ni un solo texto sin traducir".
- S6: "vamos a ir paso a paso para hacer que todo sea configurable" (each component in its own step).
- Standing: copy WacOS/Filey behavior only, Bruma's own look; conventional commits, no AI attribution, never push; user-facing text only through Tr/TrMark/TrN (the audit test enforces it); English in code/docs/commits.

## Decisions taken while the user is away (change them on return if wrong)
- D1: the settings window lives in the Bruma process on the main thread (own window class, custom frame like the explorer), not a separate exe: no new payload file, no cross-process messages, `SettingsStore` stays UI-thread only.
- D2: settings are described as data (schema: key, type, default, group, apply). Defaults live in ONE table, so "restore defaults" is one operation and no default is duplicated at read sites.
- D3: a change applies live: the schema entry names an apply callback, run on the UI thread after Set. Things that cannot change live (decided per entry) say "applies after restart" in the UI.
- D4: Win+I is a fourth hotkey in the existing low-level hook, switch `settings.win_i` (default on).
- D5: theme = mutable palette (Dark, Light) selected by `appearance.theme` = system|light|dark (default system), follows `ImmersiveColorSet` changes; every window repaints through one repaint-all list.
- D6: languages to ship: es, fr, de, pt-BR, it, ja, zh-Hans, ko, ru (+ English) = 10, written by parallel writers using the Windows terminology of each language; a test proves completeness.
- D7: new widgets for the panel (toggle, dropdown, slider, button, reorderable list, text field) are written once in `src/ui` + `src/shell/settings_*` and shared; no per-page drawing code.

## Tasks (order matters: foundations, then window, then components, then translations)
- T1 [done 19ea8b5] settings schema + defaults + reset + change observers (core, tested). inline.
- T2 [partial 722e113, 1788cce: palette, bar/dock/menus/spotlight/glass; explorer, panels, snip, picker, account still to check] theme palette: mutable tokens, Light palette, system detection, repaint-all; migrate the hard-coded colour literals (13 files, ~40 lines) to tokens; every component looks right in both themes (screenshots). Palette inline; file migrations by parallel writers (disjoint file groups).
- T3 [done b8b1bb4: window, Win+I, General/Appearance/Island/Dock/Spotlight/Files/Screenshots] settings window skeleton + widgets + Win+I + General page (component switches, reset, language, theme). inline.
- T4 component pages, one commit each, each = schema keys + live apply + page + tests + Tr strings:
  - T4a Bar [partial: app name + desktop dots on/off done; right-pill icons, order and spacing open]: left items (avatar, app name, desktop dots) show/order/spacing; right pill items show/order; clock options.
  - T4b Island [partial: notices (clipboard/drives/bluetooth) + tabs on/off done; master switch, lyrics button, privacy dot, notice duration still open]: master switch, pages (Media, Weather, Timer, Clipboard, Wallpaper) on/off + order, media options (lyrics button, lyrics in the collapsed bar), collapsed notices (clipboard, privacy dot, Bluetooth, drive connect/removal), notice duration.
  - T4c Dock: master switch (exists), icon size, running apps, previews, taskbar takeover.
  - T4d Spotlight: master switch, Win key, result sources (apps, calculator, web, files row, updates row).
  - T4e Files (explorer): Win+E, take folders, file-dialog replacement switch + program list, default view, hidden/extension view prefs, sidebar sections.
  - T4f Control Center tiles show/order; services (weather, lyrics, updates check, snip options, hotkeys).
- T5 [done 76cbba3: es fr de pt-BR it ja zh-Hans ko ru; new strings go through addkeys script + audit] languages: tool that lists the keys, 9 writers in parallel (one language file each), registry lines, completeness test green, language chooser verified live.
- T6 closure: ADRs (settings, theme, i18n), README, installer/uninstaller check (settings.ini untouched), independent verifier over the high-risk items (Win+I hotkey, reset-defaults), final full test + live pass, Risk lines.

## Log
- L1 (2026-11-28): "Vale, sabiendo todo el plan por qué cosa quiere comenzar? Mira, haz un plan grande con todo por que voy a salir y no voy a poder estar mandándote y diciendote que hacer, entonces te voy a dejar haciendo todo el trabjo y cuando vuelva solo sea corregir cosas. Voy a demorame horas, así que no quiero que pares de trabajar. Así que harás una plan detallado y llevarás a acabo todo sin que yo te diga que continues"
- L2 (2026-11-28): settings vision messages (see S2, S3) and the light-mode request (S4); language foundation done in commits f23edc7, 93caaa4, 4c50f8b, 63596fb, 5c1040b.
- L3 (2026-11-28): window height raised to 660 DIP so the Island page (11 rows) needs no scrolling; the next long page needs a scroll view.
- L4 (2026-11-28): live checks done: Win+I window, theme light/dark/system (bar, dock, explorer, settings), language switch es, island tabs/notices, bar left items. Still unchecked on screen: panels, Spotlight, popup menus in light; restore-defaults button.
- L5 (2026-11-28): user asked to do everything that was listed as missing. Done and checked on screen: right-pill icons (show, hide, order, spacing), island master switch and notice time, dock (size, magnification, pinned only, previews), Control Center modules on/off, explorer default view, Open/Save dialog switch + scope + list editor, light theme in Control Center, calendar, Spotlight, explorer, menus; Restore button (keeps pins, tray, dialog state). Fixed on the way: clicks on a button over a row, file type label word order, Restore turning the dialog hook off (keys now non-resettable).
- Not done: switching the bar itself off, reordering the Control Center grid, native review of the translations, independent verifier run.

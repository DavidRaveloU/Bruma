# Bruma: languages (i18n foundation, then translations)
Branch: feat/explorer-ops. Delivery: ask-on-risk, commits per component, no push. Test runner: build/windows-x64/Release/bruma_tests.exe

## Specs
- S1: "por defecto se usará el del sistema, pero en el panel que harémos, el usuario podrá elegir el idioma que quiere" (language = "system" or a code, stored as `language` in settings.ini).
- S2: "Si el usuario tiene un lenguaje que no tenemos aún hecho y tiene la opcion de usar el del sistema, entonces se aplica el inglés."
- S3: "si el dia de mañana se agrega otro lenguaje, el código debe permitir que sea facil" (a language is one new file plus one registry line).
- S4: "al menos 8 idiomas traducidos correctamente, como so lo hubiese traducido microsoft para windows" (phase 2, after the foundation).
- S5: "no se te tiene que escapar ni un solo texto sin traducir" (every user-facing string goes through the catalog; a test proves each language covers every key).

## Design
- Key = the English text. `Tr(L"Open")` looks up the current language and falls back to the English text; `TrMark(L"Go back")` marks a literal in a static table and returns it unchanged (the display site calls `Tr(var)`).
- Plurals: one key `"{0} item|{0} items"`; a translation holds one form per plural form of its language, split by `|`; `TrN(n, key)` picks the form. Placeholders are `{0}`, `{1}`, filled by `TrFormat`.
- Languages: `src/core/lang/<code>.cpp` defines a table; `src/core/lang/registry.cpp` lists them. `Resolve(setting, preferredTags)` is pure and tested (exact tag, then base language, then zh scripts, then English).
- A test scans `src/` for `Tr(`/`TrMark(` keys and checks every registered language has exactly those keys.

## Tasks
- T1 (S1,S2,S3): core i18n (catalog, plural, format, resolve) + tests + `language` setting + system language detection + startup wiring. inline. commit: pending
- T2 (S5): move every user-facing string to Tr/TrMark, by component, English only. delegated, 3 parallel units (explorer, panels, app/installer; writer reason: disjoint surfaces, several minutes each). commits: 93caaa4, 4c50f8b, 63596fb (merged)
- T3 (S5): completeness test over the sources and an audit scan for raw literals (tests/i18n_source_tests.cpp, tests/i18n_allow.txt). inline. commit: this one
- T4 (S4): the languages themselves. separate round, after the Win+I panel exists.

## Log
- L1 (2026-11-28): "Listo, trabaja bien. Hay un trabajo extenso que aún no hemos hecho, y es todo el tema de language, por defecto se usará el del sistema, pero en el panel que harémos, el usuario podrá elegir el idioma que quiere, para eso habrá que hacer al menos 8 idiomas traducidos correctamente, como so lo hubiese traducido microsoft para windows. Y si el dia de mañana se agrega otro lenguaje, el código debe permitir que sea facil. Si el usuario tiene un lenguaje que no tenemos aún hecho y tiene la opcion de usar el del sistema, entonces se aplica el inglés. Qué piensas que debemos hacer primero, el todo el tema de traducciones o el panel de configuracion (win+i)?"
- L2 (2026-11-28): "Sí, dale, no se te tiene que escapar ni un solo texto sin traducir" (answer to: base de idiomas first, then panel, then translations).
- L3 (2026-11-28): "Y aún nos queda otra cosa. Hacer el modo claro de todos (bar, spotlight, dock, file explorer, todo). El usuario podrá elegir entre \"Usar el del sistem\", \"Claro\", \"Oscuro\"" (separate feature, after the settings panel).

# Installer wizard Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the MessageBox plus progress window of `BrumaSetup.exe` with a Direct2D setup wizard (sidebar steps, Back/Continue), keeping the whole CLI working.

**Architecture:** The page/flow logic is a pure model in `bruma_core` (unit tested). Drawing, hit-testing and the window live in `src/setup/wizard_ui.*` (Direct2D/DirectWrite, Bruma's `ui/theme.h` palette, light/dark from Windows). `src/setup/main.cpp` stays the engine (`DoInstall`, `DoUpdate`, `DoUninstall`) and the CLI; it hands the wizard a `Job` that runs on a worker thread and reports progress.

**Tech Stack:** C++20, Win32, Direct2D/DirectWrite/WIC, CMake, the existing `tests/check.h` runner (`bruma_tests`).

**Spec:** `docs/superpowers/specs/2026-12-02-installer-wizard-design.md`

## Global Constraints

- Per-user install to `%LOCALAPPDATA%\Programs\Bruma`, no admin, HKCU only.
- Artifacts (code, comments, UI text, docs, commits) in English; commits are conventional, no AI attribution.
- Every existing CLI option keeps its meaning and exit codes: `--silent` never opens a window; `--update` opened by Bruma (`update_check.cpp:135`, no `--silent`) shows the wizard straight on the Working page.
- New UI strings go through `Tr(L"...")` in English; no new keys in `src/core/lang/*.cpp` (missing keys fall back to English).
- Visuals follow `ui/theme.h` (teal accent `0x5C9FAD`, dark navy base, `UiFont`), not WacOS's macOS look.
- `kPayload` and the zip/installer packaging are untouched.
- Real verification is done on this machine's real install location, never in `%TEMP%` (scratch dirs are allowed only for quick engine checks before that, and never count as verification).

## Review Focus

- Close (X) or Esc while Working must do nothing, and the window must not be closable until Done; after a failure Close works.
- The installer run from inside the install folder (Settings > Apps > Uninstall) must still uninstall and delete itself.
- Setup started while Bruma is running: Bruma is closed first, restarted only if "Open Bruma when finished" is on.
- A failed install shows the error text and the log path, the Done page offers Close only, exit code stays 1.
- High-DPI (150%) and dark/light: no clipped text, window fully on the work area.

---

### Task 1: Wizard model

**Files:**
- Create: `src/core/setup_wizard.h`, `src/core/setup_wizard.cpp`
- Create: `tests/setup_wizard_tests.cpp`
- Modify: `CMakeLists.txt` (add the .cpp to `bruma_core` next to `folder_verb.cpp:34`, the test next to `:305`), `tests/test_main.cpp` (declare and call `RunSetupWizardTests()` like `RunFolderVerbTests`)

**Interfaces:**
- Produces, namespace `bruma::core::setup`:
  - `enum class Flow { Install, Update, Uninstall };`
  - `enum class Page { Home, Welcome, Options, Confirm, Working, Done };`
  - `struct Start { Flow flow; Page page; bool chooser; };`
  - `Start StartFor(bool installed, bool wantUpdate, bool wantUninstall);` not installed: Install/Welcome; `wantUninstall`: Uninstall/Confirm; `wantUpdate`: Update/Working; installed with neither: page Home, flow Update, `chooser` true.
  - `std::vector<Page> Sequence(Flow flow);` Install: Welcome, Options, Working, Done; Update: Working, Done; Uninstall: Confirm, Working, Done.
  - `bool Next(Flow flow, Page& page);` false at Done. From Home it is never called (the UI picks the flow, then `page = Sequence(flow).front()`).
  - `bool Back(Flow flow, bool chooser, Page& page);` false from Working and Done; from the first page of the sequence goes to Home only when `chooser`.
  - `int StepIndex(Flow flow, Page page);` index in `Sequence`, -1 for Home.
  - `const wchar_t* StepLabel(Flow flow, Page page);` English: Welcome, Options, Confirm, Done; Working is "Removing" for Uninstall and "Installing" otherwise.

- [ ] **Step 1: Write the failing tests** in `setup_wizard_tests.cpp`, `void RunSetupWizardTests()`: `StartFor(false,false,false)` is Install/Welcome/no chooser; `StartFor(true,false,false)` is page Home with chooser; `StartFor(true,false,true)` is Uninstall/Confirm; `StartFor(true,true,false)` is Update/Working; the three `Sequence` lists; `Next` walks Install to Done and returns false there; `Back` from Working is false for every flow; `Back` from Confirm is true to Home only with `chooser`; `StepIndex(Flow::Install, Page::Options) == 1`, `StepIndex(Flow::Install, Page::Home) == -1`; `StepLabel(Flow::Uninstall, Page::Working)` is "Removing".
- [ ] **Step 2: Run** the project's existing build and the `bruma_tests` target; expected: compile error, header missing.
- [ ] **Step 3: Implement** the header/source with the signatures above; plain switch/vector code.
- [ ] **Step 4: Run the tests**; expected: all pass, including the pre-existing ones.
- [ ] **Step 5: Commit** `feat(setup): the page and flow model of the installer wizard`.

### Task 2: Install options in the engine and the CLI

**Files:**
- Modify: `src/setup/main.cpp`

**Interfaces:**
- Produces: `Options` gains `bool autostart = true; bool useExplorer = true;`. New flags `--no-autostart` (no Run value written, and an existing one is removed) and `--no-explorer` (writes `explorer.enabled=0` to the user's settings through `platform::SettingsStore` Load/Set/Save; without the flag the setting is left untouched). `RegisterSystem(dir, version, bool autostart)`. `bool HasAutostart()` true when the Run value `Bruma` exists. Usage text and the header comment list the new flags.
- Consumes: nothing from Task 1.

- [ ] **Step 1: Add the flags and fields in `ParseArguments`**, thread `autostart` into `RegisterSystem` (delete the Run value when false), and apply `--no-explorer` in `DoInstall` after `CloseBruma` and before the copy so a running Bruma cannot overwrite the file.
- [ ] **Step 2: Quick engine check in a scratch dir** (dev check only): `BrumaSetup --silent --dir <scratch> --source <build output> --no-launch --no-autostart --no-explorer`; expected exit 0, no `Bruma` value under `HKCU\...\Run` afterwards, `explorer.enabled=0` in `%APPDATA%\Bruma\settings.ini`. Restore that setting afterwards; remove the scratch dir and its registry entries (`--uninstall --dir <scratch>`).
- [ ] **Step 3: Verify the old behavior is unchanged**: the same command without the two flags writes the Run value and does not touch `explorer.enabled`.
- [ ] **Step 4: Commit** `feat(setup): --no-autostart and --no-explorer`.

### Task 3: Wizard drawing and `--preview`

**Files:**
- Create: `src/setup/wizard_ui.h`, `src/setup/wizard_ui.cpp`, `src/setup/setup.rc`
- Modify: `CMakeLists.txt` (`BrumaSetup` gets `src/setup/wizard_ui.cpp src/setup/setup.rc`, and links `bruma_ui d2d1 dwrite windowscodecs dwmapi`), `src/setup/main.cpp` (only the `--preview` switch)

**Interfaces:**
- Consumes: `bruma::core::setup::*` (Task 1), `ui/theme.h` (`Apply(bool light)`, `Accent`, `Text`, `TextDim`, `BarBg`, `GroupBg`, `HoverBg`, `Danger`, `Overlay`, `UiFont`).
- Produces (`namespace bruma::setup`):
  - `struct Choices { bool startWithWindows = true, useExplorer = true, openWhenDone = true; };`
  - `struct View { Flow flow; Page page; bool chooser; std::wstring version, installedVersion, dir, status, error, logPath; int percent; bool ok; Choices choices; int homeSelection; /* 0 update, 1 uninstall */ };`
  - `struct Hit { D2D1_RECT_F rect; int id; };` ids: `kBack`, `kContinue`, `kOptionBase + n`, `kHomeBase + n`.
  - `void Paint(ID2D1RenderTarget* target, const View& view, std::vector<Hit>& hits, int hover, int focus);` draws one frame.
  - `bool RenderPreview(const std::wstring& dir);` writes PNGs `<n>-<page>-<light|dark>.png` through a WIC bitmap render target at 1.5x for: welcome, options, working (62%), done ok, done failed (error text and log path), home, confirm.
- Window metrics: client 760x500 DIP; sidebar 220 wide (logo from `setup.rc` icon id 1 = `assets/bruma.ico`, drawn via `IWICImagingFactory::CreateBitmapFromHICON`; app name; version; the step list with a dot, a tick for finished steps, the current one in accent); content with a 22px title, 13px body, a 6px-high rounded progress bar; bottom bar 64 high, Back (secondary) left of Continue (primary, accent; `Danger` on Confirm, label "Uninstall"); Done shows "Close". Copy: Welcome "Welcome to Bruma" / "This installs Bruma {version} for your account. No administrator needed." / "Location: {dir}"; Options "Start Bruma when I sign in", "Use Bruma's file explorer" (hint "Win+E, Show in folder and the Open and Save dialogs"), "Open Bruma when finished"; Home "Bruma {installedVersion} is installed" with two cards "Update to {version}" and "Uninstall"; Confirm "Remove Bruma?" / "Your settings in %APPDATA%\Bruma are kept."; Done "Bruma {version} is installed." / "Bruma was removed." / failure title "Setup could not finish" with the error and "Details: {logPath}".

- [ ] **Step 1: Add `setup.rc` and the CMake wiring**; build `BrumaSetup`; expected: it links and the exe shows the Bruma icon.
- [ ] **Step 2: Implement `Paint` and `RenderPreview`**; `BrumaSetup --preview <dir>` calls it and exits 0 (no window, no install).
- [ ] **Step 3: Run** `BrumaSetup.exe --preview <scratchpad>/preview`; expected: 14 PNGs. Open each with the Read tool and fix clipped text, overlap and contrast until light and dark both read well.
- [ ] **Step 4: Commit** `feat(setup): the wizard pages and a --preview that draws them`.

### Task 4: The window, the flows and the worker

**Files:**
- Modify: `src/setup/main.cpp`, `src/setup/wizard_ui.h`, `src/setup/wizard_ui.cpp`

**Interfaces:**
- Consumes: `Start StartFor(...)`, `Next/Back/Sequence`, `View`, `Paint` (Tasks 1 and 3), `DoInstall/DoUpdate/DoUninstall`, `HasAutostart` (Task 2).
- Produces: `using Job = std::function<bool(const Choices&, void (*sink)(const std::wstring&, int), std::wstring& error)>;` and `int RunWizard(HINSTANCE, Start start, std::wstring version, std::wstring installedVersion, std::wstring dir, Job job);` returning 0 on success, 1 on failure, 3 if the user closed before Working. `main.cpp` builds the job: Install and the Home "Update" run `DoInstall` from the embedded payload (`DoUpdate` when no embedded payload is present, i.e. `--update`); Uninstall runs `DoUninstall`; `Choices` map to `autostart`, `useExplorer`, `!noLaunch`, and the Update flow takes `autostart = HasAutostart()` and leaves the explorer setting alone.

- [ ] **Step 1: Replace `CreateSetupWindow`, `SetupProc`, `Ui`, `ShowProgress` and the MessageBox questions** with `RunWizard`; `--silent` keeps calling the engine directly with no window. Window: caption + minimize, DPI per-monitor aware, centered on the work area, dark title bar from the Windows theme (`DWMWA_USE_IMMERSIVE_DARK_MODE`), no close while Working.
- [ ] **Step 2: Mouse and keyboard**: hover and press states from `Hit` rects; Tab/Shift+Tab move a focus ring across hits, Space/Enter activate, Enter on a page with no focus is Continue, Esc is Back or Close (never while Working); the job runs on a `std::thread`, progress arrives by posted message and repaints, completion moves to Done.
- [ ] **Step 3: Uninstall from inside the install folder keeps working** (the deferred `cmd` delete in `DoUninstall` is unchanged); `--uninstall` opens on Confirm, with no Home.
- [ ] **Step 4: Build and run the whole test suite**; expected: pass. Run `--silent` install/uninstall with the same flags as before Task 3; expected: identical exit codes and files.
- [ ] **Step 5: Commit** `feat(setup): the installer is a wizard`.

### Task 5: Real verification, docs and release candidate

**Files:**
- Modify: `README.md` (Install section: the wizard and the new flags), `CMakeLists.txt` (`project(Bruma VERSION 0.2.2 ...)`), docs ADR if the repo keeps one per feature (follow `docs/` naming)

- [ ] **Step 1: Package** with `tools/package.ps1`; expected `dist\Bruma-Setup-0.2.2.exe` and the zip.
- [ ] **Step 2: Real install on this machine.** Tell the user before closing their running Bruma. Run `dist\Bruma-Setup-0.2.2.exe` over the installed 0.2.1: it opens on Home (installed), Update; check the files and version in `%LOCALAPPDATA%\Programs\Bruma`, the Start menu shortcut, the Run value, the Apps entry (version 0.2.2), and that Bruma started. Drive the keyboard (Enter) from a script and capture the window to see each page.
- [ ] **Step 3: Uninstall from Settings > Apps** (the real entry): confirm the shortcut, Run value, Apps entry, dialog hook and payload are gone and settings under `%APPDATA%\Bruma` stay; then install again with the single-file installer from a clean state (fresh Welcome/Options flow) and leave Bruma installed and running.
- [ ] **Step 4: In-app update**: `BrumaSetup --update --force` from the installed copy opens the wizard on Working and finishes (needs the published release, so run it after the user publishes).
- [ ] **Step 5: Commit** `chore(release): 0.2.2` and the docs. Publishing (`tools/publish.ps1`, tag, push) waits for the user's explicit OK.

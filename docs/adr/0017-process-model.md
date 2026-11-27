# ADR 0017: Process model: one shell process, features as modules

Status: accepted

## Context

The bar is done and more shell features are coming: a screenshot tool, a dock, a launcher
(Spotlight), and others after them. The question is whether each one is its own executable
or all of them live in `Bruma.exe`.

WacOS, the reference project, went with several executables (the screenshot tool, the file
browser, settings), some kept resident and hidden so they appear at once, talking through
registered window messages and `WM_COPYDATA`. Its notes record what that cost: a global
keyboard hook that was starved by a busy machine made the keyboard and pointer stutter, and
every resident process carries its own graphics and runtime state.

What Bruma's features have in common: they share services (settings, media, audio, tray,
the Direct2D / DirectComposition device, theme and motion tokens), they must open instantly
from a shortcut or a click, and the "one panel open at a time" rule already lives in
`PanelHost`.

## Decision

**One shell process.** Bar, island, panels, the dock, the launcher and the screenshot tool
all live in `Bruma.exe`.

- *Performance.* No resident helper per feature: a separate process pays for its own
  Direct2D, DirectWrite and WinRT state whether or not it is used (tens of megabytes each,
  not measured here), and every request to it crosses a process boundary. In one process a
  feature costs its code until it opens, and opens with no spawn or IPC.
- *Functionality.* Features share the services above instead of each re-reading settings or
  re-opening audio, and the panel host can keep one thing open at a time across all of them.
- *Stability.* Handled with threads and seams, below, not with processes by default.

**Threads for responsiveness.**
- The keyboard hook (needed for Win+Shift+S, which `RegisterHotKey` cannot take from
  Windows) runs on a thread of its own at high priority. In the hook there is a table lookup
  and a `PostMessage`, nothing else: no allocation, no I/O, no locks that the UI thread
  holds. Windows drops a low-level hook that answers too slowly.
- A feature that takes the whole screen (the screenshot overlay) runs its windows on its own
  UI thread, so a slow capture never freezes the bar and the bar never delays the overlay.

**Seams, so any feature can leave the process later.** Each feature is a module with a small
surface: it creates itself, declares the shortcuts it owns, and opens and closes. Shortcuts
are registered in one table owned by the hotkey service; a feature never reaches into
another's windows. What features share goes through `platform/` services, as today.

**When a feature does get its own process:**
- long-running heavy media work, such as screen recording and encoding (`BrumaRecorder.exe`,
  started on demand, never resident);
- anything that needs another privilege level;
- a feature that proves unstable (it has taken the shell down twice) or that holds a lot of
  memory while idle.

## Consequences

- A crash in any feature takes the bar with it. `BrumaGuard.exe` makes that survivable: Bruma
  starts it at launch, and when Bruma ends with a crash exit code (an NTSTATUS error) it puts
  the notification banners back and starts Bruma again. A clean exit and "End task" are the
  user's choice and are not restarted. Three crashes inside a minute stop the restarts, so a
  shell that crashes on start does not loop (`core/guard_policy`, tested).
- Features free what they hold when they close (a screenshot of three 4K screens is over
  100 MB); an open feature's memory is not allowed to stay behind.
- Pure logic (shortcut state machine, selection geometry, naming) lives in `core/` with
  tests, because the window code has none.

## Spotlight

Spotlight runs on its own UI thread like the snip and colour tools. While closed it keeps only the app index and the usage table; the window, its surface and the fonts are created on open and released on close; the GPU device (its own, since the shell's is single-threaded) is made on the first opening and kept. The app list is enumerated on a worker thread and refreshed when older than five minutes.

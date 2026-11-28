# ADR 0021: File explorer

Status: accepted

## Context

Bruma has no file manager. The reference for behavior is Filey (a File Pilot replica); the
reference for structure is WacOS's Finder. The look must be Bruma's own, not a copy of either.

## Decision

- **A module of `Bruma.exe`**, following ADR 0017 and the Spotlight pattern: one UI thread serves
  every explorer window, a message-only window takes cross-thread posts, a private
  `gfx::Device`, pimpl in `shell/explorer.cpp`. Win+E is a `HotkeyMachine` chord.
- **Pure logic in `core` and `ui`, tested** (`tests/explorer_tests.cpp`): sorting and fuzzy filter
  (`fs_list`), history and paths (`nav_history`), selection and type-ahead, text editing, tabs,
  commands, session text, layout and list hit-testing. Win32 and COM live in `platform`
  (`fs_enumerate`, `fs_watch`, `known_folders`, `file_icons`).
- **Our own frame.** The window is `WS_POPUP | WS_THICKFRAME` with `WS_EX_NOREDIRECTIONBITMAP`: no
  system title bar (`WM_NCCALCSIZE` makes the client the whole window), edges and corners resize
  through `WM_NCHITTEST`, the empty part of the tab strip drags (and double-click maximizes), and the
  minimize / maximize / close buttons are drawn in that strip. A native frame with that style would
  be invisible, which is why the first version used `WS_OVERLAPPEDWINDOW`; it also flashed white and
  black while resizing, because the surface was recreated empty at every size. The DirectComposition
  surface now only grows, in 256 px steps, so a resize reuses it. Content is drawn with Direct2D.
- **Nothing blocks painting.** Folders are listed on a worker with a cancel flag and a generation
  number; icons and thumbnails come from three workers with a newest-first queue, cached by type
  (programs and thumbnails by path). Painting asks the cache and shows a glyph until the image arrives.
- **Changes on disk** come from `ReadDirectoryChangesW`, debounced, and reload keeping selection.
- **Session**: one text file, tabs only (folder, sort, view, hidden). History, scroll and filter are not kept.

## Consequences

- Phase 1 is read-only. Phase 2 (copy, move, delete to the Recycle Bin, rename, drag and drop,
  context menu) touches data that cannot be rebuilt: it needs its own ADR and independent verification.
- Text input is custom (no IME or accessibility yet).
- `shell/` and most of `platform/` are verified by hand, not by tests.
- The icon cache is dropped whole at 4000 entries; the session file keeps the last window closed.

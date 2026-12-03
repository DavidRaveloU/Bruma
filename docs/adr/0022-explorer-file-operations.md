# ADR 0022: Explorer file operations

Status: accepted

## Context

Phase 1 of the explorer (ADR 0021) only browsed. Writing to the disk can lose data, so the rules
below exist to make every change either reversible or explicitly confirmed.

## Decision

- **`IFileOperation` does the work** (`platform/file_ops`), so progress, merged folders and the
  Recycle Bin behave like Explorer's. The explorer plans first (`core/file_plan`: free names, what
  replaces what, move or copy) and the platform layer re-checks before touching anything: it
  validates every item, then executes, and an item outside the plan's replace set never overwrites.
- **Protected folders** (drive roots, the Windows folder, the user's profile and similar) are never
  moved, renamed or deleted. The check looks at the path as written and at its canonical form, so
  `..` and junctions do not get around it.
- **Delete goes to the Recycle Bin**; it is never turned into a silent permanent delete (a bin that
  cannot take the item still asks). `Shift+Delete` deletes for good, after a question.
- **Undo** (`core/undo_stack`): copy and create are undone by sending the result to the bin, move and
  rename by moving back, delete by restoring from the bin (`platform/recycle_bin`: the newest bin item
  deleted from that exact path). If the bin was emptied the undo says so and changes nothing.
- **Clipboard and drag and drop** use the standard formats (`CF_HDROP`, Preferred DropEffect), so
  they work with Explorer and other apps. Drops use OLE (`IDropTarget`, `SHDoDragDrop`); a drop does
  its work itself and reports "no effect" so the source does not delete a second time.
- **Context menu** is the shell's own `IContextMenu` (Open with, Send to, Properties, archivers).
  Cut, Copy, Delete, Rename and Open come back as verbs and go through the explorer's commands, so
  they keep the protections and the undo above. Empty space gets a short menu of explorer commands.
  Windows menus are switched to dark with the undocumented `uxtheme` ordinals 135 and 136; if they
  are missing the menu is simply light.

- **Recycle Bin view** is a place of its own (`::RecycleBin`, sidebar entry, not a real path). It lists
  each item with its original name, size, delete time and, in the status bar, the folder it came from.
  Nothing there can be opened, renamed, pasted into or deleted: its menu has Restore, Empty Recycle Bin
  (Windows asks first) and Refresh. Several items with the same name and folder restore newest first.

## Known limits

- A partial paste or a failed undo step leaves no undo entry for what did happen.
- Drag in from Windows Explorer and drag out to other apps were not tested live.
- The conflict prompt is a plain message box.

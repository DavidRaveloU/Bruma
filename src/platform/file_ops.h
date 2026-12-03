#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/file_plan.h"

struct HWND__;

namespace bruma::platform {

// Changes to files and folders, done by the shell's IFileOperation so they behave like Explorer's
// (progress, the Recycle Bin, merged folders). Call from a thread that has COM initialised as an
// apartment (the explorer's UI thread does).
//
// Nothing here decides *what* to do: the explorer plans with core::PlanTransfer first, so names
// are already free or the user has chosen to replace. What this adds is a last line of defence:
//  - an item that is not in the plan's `replace` set never overwrites anything; if a name got taken
//    in the meantime the shell keeps both under a new name;
//  - a protected folder (a drive root, the Windows folder, the user's profile ...) is never moved,
//    renamed or deleted;
//  - the Recycle Bin is used for delete, and never a silent permanent delete.

struct OpOptions {
    HWND__* owner = nullptr;  // the window the shell's progress and prompts belong to
    // No progress window, no error dialogs, and no "replace?" or "delete for good?" questions. For
    // tests and scratch work only. The Recycle Bin keeps its question even then (a question can be
    // the only thing standing between the user and a permanent delete): there it only hides progress.
    bool unattended = false;
};

struct OpResult {
    bool ok = false;
    bool cancelled = false; // the user stopped it in the shell's dialog
    long hr = 0;            // the failing HRESULT, 0 when ok
    std::wstring error;     // a sentence for the user, empty when ok
    std::size_t done = 0;   // items already changed when a later step failed (the error says so too)
};

// Copies or moves the planned items into `destDir`. Items with `replace` overwrite (a folder is
// merged), the rest never do.
OpResult TransferItems(core::TransferKind kind, const std::vector<core::PlannedItem>& items, const std::wstring& destDir,
                       const OpOptions& options = {});

// Sends items to the Recycle Bin.
OpResult TrashItems(const std::vector<std::wstring>& paths, const OpOptions& options = {});

// Deletes items for good. The shell asks first unless `options.unattended`.
OpResult DeleteItemsPermanently(const std::vector<std::wstring>& paths, const OpOptions& options = {});

// Gives `path` a new name in its own folder. Refuses a name Windows rejects, and a name another item
// of that folder already has (changing only the case of the same name is fine).
OpResult RenameItem(const std::wstring& path, const std::wstring& newName, const OpOptions& options = {});

// Makes a new empty folder or file named `name` in `parent`. Never touches an existing item: a taken
// name is an error, so the caller picks one with core::UniqueName first.
OpResult CreateFolder(const std::wstring& parent, const std::wstring& name);
OpResult CreateEmptyFile(const std::wstring& parent, const std::wstring& name);

// The one spelling of a path every check should use: `.` and `..` resolved, forward slashes turned
// into backslashes, the extended-length prefix dropped, short (8.3) names, junctions and symbolic
// links resolved. A path that does not exist yet is resolved through its nearest existing folder.
// Plan transfers with canonical paths, so "C:/a/./b" and the same place spelled with the extended
// prefix are one place to the planner.
std::wstring CanonicalPath(const std::wstring& path);

// The folders the explorer refuses to touch, for core::IsProtectedFolder.
std::vector<std::wstring> ProtectedFolders();
// Adds folders to that list for the life of the process. Tests protect a scratch folder with it, so
// the guard can be proven without pointing a destructive call at a real system folder.
void AddProtectedFolder(const std::wstring& path);

} // namespace bruma::platform

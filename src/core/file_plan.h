#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace bruma::core {

// Decisions the explorer takes before it touches a file: is a name allowed, what is the next free
// name, and what a copy or a move of several items into a folder will do. Pure (the file system is
// asked through callbacks), so the rules that protect the user's data are tested.

// Why `name` cannot be a file or folder name on Windows, or "" when it can: empty, a character
// Windows rejects (< > : " / \ | ? * and control characters), a trailing space or dot, a device name
// (CON, NUL, COM1, LPT1 ... also with an extension), or longer than 255 characters.
std::wstring NameProblem(const std::wstring& name);

// How many characters of `name` an inline rename selects at first: all of a folder's name, and a
// file's name without its extension ("report.final.txt" -> "report.final"; ".gitignore" and a name
// without a dot are selected whole).
std::size_t StemLength(const std::wstring& name, bool dir);

// `name` itself when `taken` says it is free, otherwise "name (2)", "name (3)" ... with the number
// before a file's extension. `taken` should compare the way the file system does (ignoring case).
std::wstring UniqueName(const std::wstring& name, bool dir, const std::function<bool(const std::wstring&)>& taken);

// True for a folder that must never be deleted, moved or renamed from the explorer: a drive root,
// a network share root, or one of `protectedFolders` (the Windows folder, Program Files, the user
// profile and the folders that hold it; the platform supplies them). Only the folder itself counts:
// what is inside it is the user's to change. Ignores case and a trailing backslash.
// True when `path` is `folder` or lies below it (ignoring case and a trailing backslash). A plain
// string comparison: give it canonical paths (platform::CanonicalPath) so aliases cannot slip by.
bool IsInsideFolder(const std::wstring& path, const std::wstring& folder);

// True when both paths are on the same drive (or the same network share): a move there is a rename,
// anywhere else it is a copy plus a delete. Case is ignored; a path with no drive says false.
bool SameVolume(const std::wstring& a, const std::wstring& b);

// What a drop does. Ctrl forces a copy, Shift forces a move, otherwise the same volume moves and
// another copies (as Explorer does). What the source does not allow is never chosen; None when
// nothing it allows fits.
enum class DropOp { None, Copy, Move };
DropOp ChooseDropOp(bool ctrl, bool shift, bool sameVolume, bool canCopy, bool canMove);

bool IsProtectedFolder(const std::wstring& path, const std::vector<std::wstring>& protectedFolders);

enum class TransferKind { Copy, Move };

// What to do when the destination already has an item with the same name.
enum class Conflict {
    Ask,      // do not decide: the item is reported in `TransferPlan::conflicts` for the user
    Replace,  // overwrite it
    KeepBoth, // put the new one next to it under a free name
    Skip,     // leave both alone
};

struct TransferSource {
    std::wstring path;
    bool dir = false;
};

struct PlannedItem {
    std::wstring source;
    std::wstring destName; // the name it gets in the destination folder
    bool replace = false;  // an existing item of that name is overwritten
};

struct TransferPlan {
    std::vector<PlannedItem> items;
    std::vector<std::wstring> skipped;   // sources that need nothing done (or that the policy skips)
    std::vector<std::wstring> conflicts; // sources whose name is taken, when the policy is Ask
    std::wstring error;                  // when not empty the whole transfer is refused and nothing else is set
};

// Plans putting `sources` into the folder `destDir`.
//  - A folder cannot go into itself or one of its own subfolders: the whole transfer is refused.
//  - Moving an item into the folder it is already in does nothing (skipped); copying it there makes
//    a duplicate under a free name, whatever the policy.
//  - Two sources with the same name end up with different names: the second is a conflict with the
//    first.
//  - `exists(path)` says whether `path` is taken in the destination; names compare ignoring case.
TransferPlan PlanTransfer(TransferKind kind, const std::vector<TransferSource>& sources, const std::wstring& destDir,
                          Conflict policy, const std::function<bool(const std::wstring&)>& exists);

} // namespace bruma::core

#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bruma::core {

// What the explorer did to files, kept so Ctrl+Z can take it back. Pure: the stack only remembers and
// says what undoing means; the explorer carries it out with platform/file_ops.

enum class UndoKind { Rename, Create, Copy, Move, Trash };

struct UndoEntry {
    UndoKind kind = UndoKind::Rename;
    // (path before, path after) for each item. A created item has no "before"; a trashed one has no "after".
    std::vector<std::pair<std::wstring, std::wstring>> pairs;
    // The operation overwrote something. Undoing it cannot bring that back, and the explorer should say so.
    bool replacedSomething = false;
    std::wstring label; // "Rename a.txt", shown as "Undo Rename a.txt"
};

// The last `maxDepth` operations, newest on top.
class UndoStack {
public:
    explicit UndoStack(std::size_t maxDepth = 100) : maxDepth_(maxDepth) {}

    void Push(UndoEntry entry);
    bool CanUndo() const { return !entries_.empty(); }
    std::size_t Size() const { return entries_.size(); }
    const UndoEntry* Top() const { return entries_.empty() ? nullptr : &entries_.back(); }
    std::optional<UndoEntry> Pop();
    void Clear() { entries_.clear(); }

private:
    std::vector<UndoEntry> entries_;
    std::size_t maxDepth_;
};

// One step of taking an operation back.
enum class UndoStep {
    RenameBack, // give `path` the leaf name of `target`
    MoveBack,   // move `path` to `target`
    Trash,      // send `path` to the Recycle Bin (a copy or a new item is undone this way, so nothing is lost for good)
    Restore,    // bring `path` back from the Recycle Bin to where it was
};

struct UndoAction {
    UndoStep step = UndoStep::Trash;
    std::wstring path;
    std::wstring target;
};

// The steps that undo `entry`, in the order to run them (the last item first).
std::vector<UndoAction> PlanUndo(const UndoEntry& entry);

} // namespace bruma::core

#include "core/undo_stack.h"

namespace bruma::core {

void UndoStack::Push(UndoEntry entry) {
    if (entry.pairs.empty() || maxDepth_ == 0) return; // nothing was done, nothing to take back
    entries_.push_back(std::move(entry));
    if (entries_.size() > maxDepth_) entries_.erase(entries_.begin());
}

std::optional<UndoEntry> UndoStack::Pop() {
    if (entries_.empty()) return std::nullopt;
    UndoEntry top = std::move(entries_.back());
    entries_.pop_back();
    return top;
}

std::vector<UndoAction> PlanUndo(const UndoEntry& entry) {
    std::vector<UndoAction> steps;
    for (auto it = entry.pairs.rbegin(); it != entry.pairs.rend(); ++it) {
        const std::wstring& before = it->first;
        const std::wstring& after = it->second;
        switch (entry.kind) {
        case UndoKind::Rename:
            if (!before.empty() && !after.empty()) steps.push_back({UndoStep::RenameBack, after, before});
            break;
        case UndoKind::Move:
            if (!before.empty() && !after.empty()) steps.push_back({UndoStep::MoveBack, after, before});
            break;
        case UndoKind::Copy:
        case UndoKind::Create: // the copy or the new item goes to the bin: recoverable, unlike a delete
            if (!after.empty()) steps.push_back({UndoStep::Trash, after, {}});
            break;
        case UndoKind::Trash:
            if (!before.empty()) steps.push_back({UndoStep::Restore, before, {}});
            break;
        }
    }
    return steps;
}

} // namespace bruma::core

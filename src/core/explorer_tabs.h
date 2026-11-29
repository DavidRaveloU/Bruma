#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/fs_list.h"
#include "core/nav_history.h"

namespace bruma::core {

enum class ViewMode { Details, Grid, GridLarge, GridXL, Carousel };
// The three icon sizes share one layout; Details and Carousel show the folder as rows.
inline bool IsIconView(ViewMode mode) { return mode == ViewMode::Grid || mode == ViewMode::GridLarge || mode == ViewMode::GridXL; }

// What one tab remembers about the folder it shows.
struct ExplorerTab {
    explicit ExplorerTab(std::wstring path) : history(std::move(path)) {}

    NavHistory history;
    SortSpec sort;
    ViewMode view = ViewMode::Details;
    bool showHidden = false;
    std::wstring filter;
    float scroll = 0;
    std::wstring focusName; // the entry that had the focus, to find it again after a reload
};

// The tabs of one explorer window. Pure, so it is tested; the window only draws it.
class ExplorerTabs {
public:
    explicit ExplorerTabs(std::wstring startPath);

    std::size_t Count() const { return tabs_.size(); }
    std::size_t ActiveIndex() const { return active_; }
    ExplorerTab& Active() { return tabs_[active_]; }
    const ExplorerTab& Active() const { return tabs_[active_]; }
    ExplorerTab& At(std::size_t i) { return tabs_[i]; }
    const ExplorerTab& At(std::size_t i) const { return tabs_[i]; }

    // Opens a tab next to the active one and makes it active. Returns its index.
    std::size_t Open(const std::wstring& path);
    // The view a tab opened from now on starts with (the settings); a duplicate keeps its source's.
    void SetOpenView(ViewMode view) { openView_ = view; }
    // A copy of the active tab (its history, sort and view too), placed after it and made active.
    std::size_t Duplicate();
    void Activate(std::size_t i);
    void Next();
    void Previous();
    // Closes tab `i`. The last tab is never closed (returns false). The folder is remembered so
    // `Reopen` can bring it back.
    bool Close(std::size_t i);
    // Opens the folder of the most recently closed tab; false when there is none.
    bool Reopen();
    // Moves tab `from` to position `to` (clamped), keeping the same tab active.
    void Move(std::size_t from, std::size_t to);

private:
    std::vector<ExplorerTab> tabs_;
    std::size_t active_ = 0;
    std::vector<std::wstring> closed_;
    ViewMode openView_ = ViewMode::Details;
};

} // namespace bruma::core

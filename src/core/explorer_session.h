#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "core/explorer_tabs.h"

namespace bruma::core {

// What is kept of an explorer window between runs: its tabs (folder, sort, view, hidden files)
// and which one was active. History, scroll and filter are not kept: a restored tab starts clean
// at its folder. Pure, so it is tested; the shell reads and writes the text.
struct TabState {
    std::wstring path;
    SortSpec sort;
    ViewMode view = ViewMode::Details;
    bool showHidden = false;
};

struct SessionState {
    std::vector<TabState> tabs;
    std::size_t active = 0;
};

// One line per tab, "active=N" first:
//   active=1
//   tab=C:\Users\Ada<TAB>0<TAB>1<TAB>0<TAB>0     (path, sort key, ascending, grid view, hidden)
std::wstring SerializeSession(const SessionState& session);

// Reads that text back. Lines that make no sense are skipped, at most `kMaxSessionTabs` tabs are
// taken, `active` is brought inside the list, and an empty or unreadable text gives no tabs.
SessionState ParseSession(const std::wstring& text);
inline constexpr std::size_t kMaxSessionTabs = 40;

// The state of a live window's tabs, and a window's tabs from a state.
SessionState CaptureSession(const ExplorerTabs& tabs);
ExplorerTabs RestoreSession(const SessionState& session, const std::wstring& fallbackPath);

} // namespace bruma::core

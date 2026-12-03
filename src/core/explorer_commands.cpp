#include "core/explorer_commands.h"

#include <cwctype>
#include <string>

#include "core/i18n.h"

namespace bruma::core {
using i18n::TrMark;
namespace {

using C = ExplorerCommand;

const CommandInfo kTable[] = {
    {C::Back, L"back", TrMark(L"Go back"), L"Alt+Left"},
    {C::Forward, L"forward", TrMark(L"Go forward"), L"Alt+Right"},
    {C::Up, L"up", TrMark(L"Go to parent folder"), L"Alt+Up"},
    {C::Refresh, L"refresh", TrMark(L"Refresh"), L"F5"},
    {C::FocusAddress, L"focus_address", TrMark(L"Edit address"), L"Ctrl+L"},
    {C::FocusFilter, L"focus_filter", TrMark(L"Filter this folder"), L"Ctrl+F"},
    {C::ClearFilter, L"clear_filter", TrMark(L"Clear filter"), L"Esc"},
    {C::NewTab, L"new_tab", TrMark(L"New tab"), L"Ctrl+T"},
    {C::CloseTab, L"close_tab", TrMark(L"Close tab"), L"Ctrl+W"},
    {C::ReopenTab, L"reopen_tab", TrMark(L"Reopen closed tab"), L"Ctrl+Shift+T"},
    {C::NextTab, L"next_tab", TrMark(L"Next tab"), L"Ctrl+Tab"},
    {C::PreviousTab, L"previous_tab", TrMark(L"Previous tab"), L"Ctrl+Shift+Tab"},
    {C::DuplicateTab, L"duplicate_tab", TrMark(L"Duplicate tab"), L"Ctrl+Shift+K"},
    {C::NewWindow, L"new_window", TrMark(L"New window"), L"Ctrl+N"},
    {C::ToggleHidden, L"toggle_hidden", TrMark(L"Show hidden files"), L"Ctrl+H"},
    {C::ToggleSidebar, L"toggle_sidebar", TrMark(L"Show sidebar"), L"Ctrl+B"},
    {C::ViewDetails, L"view_details", TrMark(L"Details view"), L"Ctrl+1"},
    {C::ViewGrid, L"view_grid", TrMark(L"Icon view"), L"Ctrl+2"},
    {C::ViewGridLarge, L"view_grid_large", TrMark(L"Large icon view"), L"Ctrl+3"},
    {C::ViewGridXL, L"view_grid_xl", TrMark(L"Extra large icon view"), L"Ctrl+4"},
    {C::ViewCarousel, L"view_carousel", TrMark(L"Carousel view"), L"Ctrl+5"},
    {C::SortByName, L"sort_name", TrMark(L"Sort by name"), L"Ctrl+F1"},
    {C::SortByDate, L"sort_date", TrMark(L"Sort by date"), L"Ctrl+F2"},
    {C::SortByType, L"sort_type", TrMark(L"Sort by type"), L"Ctrl+F3"},
    {C::SortBySize, L"sort_size", TrMark(L"Sort by size"), L"Ctrl+F4"},
    {C::ReverseSort, L"reverse_sort", TrMark(L"Reverse sort order"), L""},
    {C::SelectAll, L"select_all", TrMark(L"Select all"), L"Ctrl+A"},
    {C::InvertSelection, L"invert_selection", TrMark(L"Invert selection"), L"Ctrl+Shift+A"},
    {C::Open, L"open", TrMark(L"Open"), L"Enter"},
    {C::OpenInNewTab, L"open_in_new_tab", TrMark(L"Open in new tab"), L"Ctrl+Enter"},
    {C::GoHome, L"go_home", TrMark(L"Go to home folder"), L"Alt+Home"},
    {C::Copy, L"copy", TrMark(L"Copy"), L"Ctrl+C"},
    {C::Cut, L"cut", TrMark(L"Cut"), L"Ctrl+X"},
    {C::Paste, L"paste", TrMark(L"Paste"), L"Ctrl+V"},
    {C::Delete, L"delete", TrMark(L"Move to Recycle Bin"), L"Delete"},
    {C::DeletePermanently, L"delete_permanently", TrMark(L"Delete permanently"), L"Shift+Delete"},
    {C::NewFolder, L"new_folder", TrMark(L"New folder"), L"Ctrl+Shift+N"},
    {C::NewFile, L"new_file", TrMark(L"New file"), L"Ctrl+Alt+N"},
    {C::Undo, L"undo", TrMark(L"Undo"), L"Ctrl+Z"},
    {C::CopyPath, L"copy_path", TrMark(L"Copy path"), L"Ctrl+Shift+C"},
    {C::Rename, L"rename", TrMark(L"Rename"), L"F2"},
    {C::ToggleExtensions, L"toggle_extensions", TrMark(L"Show file extensions"), L""},
    {C::ToggleSystemFiles, L"toggle_system_files", TrMark(L"Show system files"), L""},
    {C::OpenConsole, L"open_console", TrMark(L"Open console here"), L""},
    {C::OpenInWindowsExplorer, L"open_in_windows_explorer", TrMark(L"Open in Windows Explorer"), L""},
    {C::ShowMenu, L"show_menu", TrMark(L"Options"), L"Ctrl+,"},
};
static_assert(sizeof(kTable) / sizeof(kTable[0]) == static_cast<std::size_t>(C::Count_), "one row per command");

std::wstring Lower(std::wstring_view s, bool dropSpaces) {
    std::wstring out;
    for (wchar_t c : s) {
        if (dropSpaces && c == L' ') continue;
        out += static_cast<wchar_t>(std::towlower(c));
    }
    return out;
}

} // namespace

const CommandInfo* Commands() { return kTable; }

const CommandInfo& InfoFor(ExplorerCommand id) { return kTable[static_cast<int>(id)]; }

const CommandInfo* FindCommand(std::wstring_view name) {
    const std::wstring want = Lower(name, false);
    for (const CommandInfo& c : kTable) {
        if (Lower(c.name, false) == want) return &c;
    }
    return nullptr;
}

const CommandInfo* FindByKeys(std::wstring_view keys) {
    const std::wstring want = Lower(keys, true);
    if (want.empty()) return nullptr;
    for (const CommandInfo& c : kTable) {
        if (Lower(c.defaultKeys, true) == want) return &c;
    }
    return nullptr;
}

} // namespace bruma::core

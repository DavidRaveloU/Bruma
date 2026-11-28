#include "core/explorer_commands.h"

#include <cwctype>
#include <string>

namespace bruma::core {
namespace {

using C = ExplorerCommand;

const CommandInfo kTable[] = {
    {C::Back, L"back", L"Go back", L"Alt+Left"},
    {C::Forward, L"forward", L"Go forward", L"Alt+Right"},
    {C::Up, L"up", L"Go to parent folder", L"Alt+Up"},
    {C::Refresh, L"refresh", L"Refresh", L"F5"},
    {C::FocusAddress, L"focus_address", L"Edit address", L"Ctrl+L"},
    {C::FocusFilter, L"focus_filter", L"Filter this folder", L"Ctrl+F"},
    {C::ClearFilter, L"clear_filter", L"Clear filter", L"Esc"},
    {C::NewTab, L"new_tab", L"New tab", L"Ctrl+T"},
    {C::CloseTab, L"close_tab", L"Close tab", L"Ctrl+W"},
    {C::ReopenTab, L"reopen_tab", L"Reopen closed tab", L"Ctrl+Shift+T"},
    {C::NextTab, L"next_tab", L"Next tab", L"Ctrl+Tab"},
    {C::PreviousTab, L"previous_tab", L"Previous tab", L"Ctrl+Shift+Tab"},
    {C::DuplicateTab, L"duplicate_tab", L"Duplicate tab", L"Ctrl+Shift+K"},
    {C::NewWindow, L"new_window", L"New window", L"Ctrl+N"},
    {C::ToggleHidden, L"toggle_hidden", L"Show hidden files", L"Ctrl+H"},
    {C::ToggleSidebar, L"toggle_sidebar", L"Show sidebar", L"Ctrl+B"},
    {C::ViewDetails, L"view_details", L"Details view", L"Ctrl+1"},
    {C::ViewGrid, L"view_grid", L"Icon view", L"Ctrl+2"},
    {C::ViewGridLarge, L"view_grid_large", L"Large icon view", L"Ctrl+3"},
    {C::ViewGridXL, L"view_grid_xl", L"Extra large icon view", L"Ctrl+4"},
    {C::ViewCarousel, L"view_carousel", L"Carousel view", L"Ctrl+5"},
    {C::SortByName, L"sort_name", L"Sort by name", L"Ctrl+F1"},
    {C::SortByDate, L"sort_date", L"Sort by date", L"Ctrl+F2"},
    {C::SortByType, L"sort_type", L"Sort by type", L"Ctrl+F3"},
    {C::SortBySize, L"sort_size", L"Sort by size", L"Ctrl+F4"},
    {C::ReverseSort, L"reverse_sort", L"Reverse sort order", L""},
    {C::SelectAll, L"select_all", L"Select all", L"Ctrl+A"},
    {C::InvertSelection, L"invert_selection", L"Invert selection", L"Ctrl+Shift+A"},
    {C::Open, L"open", L"Open", L"Enter"},
    {C::OpenInNewTab, L"open_in_new_tab", L"Open in new tab", L"Ctrl+Enter"},
    {C::GoHome, L"go_home", L"Go to home folder", L"Alt+Home"},
    {C::Copy, L"copy", L"Copy", L"Ctrl+C"},
    {C::Cut, L"cut", L"Cut", L"Ctrl+X"},
    {C::Paste, L"paste", L"Paste", L"Ctrl+V"},
    {C::Delete, L"delete", L"Move to Recycle Bin", L"Delete"},
    {C::DeletePermanently, L"delete_permanently", L"Delete permanently", L"Shift+Delete"},
    {C::NewFolder, L"new_folder", L"New folder", L"Ctrl+Shift+N"},
    {C::NewFile, L"new_file", L"New file", L"Ctrl+Alt+N"},
    {C::Undo, L"undo", L"Undo", L"Ctrl+Z"},
    {C::CopyPath, L"copy_path", L"Copy path", L"Ctrl+Shift+C"},
    {C::Rename, L"rename", L"Rename", L"F2"},
    {C::ToggleExtensions, L"toggle_extensions", L"Show file extensions", L""},
    {C::ToggleSystemFiles, L"toggle_system_files", L"Show system files", L""},
    {C::OpenConsole, L"open_console", L"Open console here", L""},
    {C::OpenInWindowsExplorer, L"open_in_windows_explorer", L"Open in Windows Explorer", L""},
    {C::ShowMenu, L"show_menu", L"Options", L"Ctrl+,"},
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

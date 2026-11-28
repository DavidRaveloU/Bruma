#pragma once
#include <string_view>

namespace bruma::core {

// Everything the explorer can be told to do, as one declarative table: the window dispatches on
// the id, the palette (later) lists the labels, and hotkeys come from `defaultKeys`.
enum class ExplorerCommand {
    Back, Forward, Up, Refresh,
    FocusAddress, FocusFilter, ClearFilter,
    NewTab, CloseTab, ReopenTab, NextTab, PreviousTab, DuplicateTab,
    NewWindow, ToggleHidden, ToggleSidebar, ViewDetails, ViewGrid, ViewGridLarge, ViewGridXL, ViewCarousel,
    SortByName, SortByDate, SortByType, SortBySize, ReverseSort,
    SelectAll, InvertSelection, Open, OpenInNewTab, GoHome,
    Copy, Cut, Paste, Delete, DeletePermanently, NewFolder, NewFile, Undo, CopyPath, Rename,
    ToggleExtensions, ToggleSystemFiles, OpenConsole, OpenInWindowsExplorer, ShowMenu,
    Count_,
};

struct CommandInfo {
    ExplorerCommand id;
    std::wstring_view name;        // stable key used in settings
    std::wstring_view label;       // shown in the palette
    std::wstring_view defaultKeys; // e.g. "Ctrl+T"; empty when unbound
};

// All commands, in the order of the enum.
const CommandInfo* Commands();
constexpr int kExplorerCommandCount = static_cast<int>(ExplorerCommand::Count_);
const CommandInfo& InfoFor(ExplorerCommand id);
// The command whose `name` matches (case ignored), or nullptr.
const CommandInfo* FindCommand(std::wstring_view name);
// The command bound by default to `keys` (case and spacing ignored), or nullptr.
const CommandInfo* FindByKeys(std::wstring_view keys);

} // namespace bruma::core

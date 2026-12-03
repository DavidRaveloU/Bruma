#pragma once
#include <windows.h>

#include <memory>
#include <string>

namespace bruma::platform {

// Lists one Files window among the windows Windows knows as Explorer's (IShellWindows), with the folder it shows.
// A program that asks for a folder through SHOpenFolderAndSelectItems (a browser's "Show in folder") waits for such a
// window to appear and gives up after about 20 s when none does, and the browser handles one request at a time. With
// the window listed the call ends at once and the window is brought forward. shortcut: the listed window answers only
// the handle and an empty document, so the file is not selected. Implement IShellBrowser and IShellView to select it.
//
// UI thread of the window only (the one that called OleInitialize).
class ShellWindowEntry {
public:
    ShellWindowEntry();
    ~ShellWindowEntry();
    ShellWindowEntry(const ShellWindowEntry&) = delete;
    ShellWindowEntry& operator=(const ShellWindowEntry&) = delete;

    void Register(HWND window);
    // The folder the window shows now; a path that is not on a file system is ignored.
    void Navigate(const std::wstring& folder);
    void Revoke();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform

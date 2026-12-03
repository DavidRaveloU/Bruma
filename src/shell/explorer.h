#pragma once
#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "core/explorer_choose.h"

namespace bruma::shell {

// The file explorer: tabs, a sidebar, a details list and an address bar, opened with Win+E.
//
// It runs on a thread of its own (ADR 0017), like Spotlight: one thread serves every explorer
// window, each with its own surface, and a private graphics device. Nothing is created until the
// first window opens, and the thread ends when Bruma does. Read-only for now: it lists, sorts,
// filters and opens, it never changes a file.
class Explorer {
public:
    Explorer();
    ~Explorer();
    Explorer(const Explorer&) = delete;
    Explorer& operator=(const Explorer&) = delete;

    bool Start(HINSTANCE instance);
    void Stop();
    // The view a new window or tab opens in: "details", "icons", "large", "xl" or "carousel" (the settings).
    void SetDefaultView(const std::string& name);
    // Whether the first window reopens the last session; when not, a fresh window opens on This PC or on Home.
    void SetStartup(bool restoreSession, bool thisPc);
    // True while a file operation (copy, delete, empty the bin ...) is running in any window. Safe from any thread.
    bool Busy() const;

    // Opens a window on `path` (the user's home folder when empty). Safe from any thread.
    // `select` is the name of an item in it to select.
    void Open(const std::wstring& path = L"", const std::wstring& select = L"");
    // Like Open, but a window already on `path` is brought to the front instead of opening another one.
    void Reveal(const std::wstring& path);

    // The choose state: a window that asks for a file, several, a folder or a name to save. Blocks the
    // caller (never the UI thread) until the window closes; empty when cancelled. The window is
    // owned by `request.owner` when that is a window.
    // `filterIndex`, when given, receives the file type the user ended on.
    std::vector<std::wstring> Choose(const core::ChooseRequest& request, int* filterIndex = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell

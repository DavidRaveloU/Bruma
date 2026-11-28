#pragma once
#include <windows.h>

#include <memory>
#include <string>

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
    // True while a file operation (copy, delete, empty the bin ...) is running in any window. Safe from any thread.
    bool Busy() const;

    // Opens a window on `path` (the user's home folder when empty). Safe from any thread.
    void Open(const std::wstring& path = L"");

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell

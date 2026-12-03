#pragma once
#include <functional>
#include <string>
#include <thread>

namespace bruma::platform {

// Tells the explorer when the folder it shows changes (a file added, removed, renamed or written).
// One watcher follows one folder; it does not look inside subfolders.
class DirWatcher {
public:
    DirWatcher() = default;
    ~DirWatcher() { Stop(); }
    DirWatcher(const DirWatcher&) = delete;
    DirWatcher& operator=(const DirWatcher&) = delete;

    // Starts following `path`, dropping any earlier folder. `onChange` runs on the watcher's own
    // thread, once, after the changes have been quiet for `settleMs`, so a burst (a copy of many
    // files) is one call. Returns false when the folder cannot be watched.
    bool Watch(const std::wstring& path, std::function<void()> onChange, unsigned settleMs = 150);
    // Stops following and waits for the thread. Safe to call twice, or without a Watch.
    void Stop();

private:
    std::thread thread_;
    void* stop_ = nullptr; // a Win32 event; kept opaque so this header needs no windows.h
};

} // namespace bruma::platform

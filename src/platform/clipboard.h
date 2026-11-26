#pragma once
#include <windows.h>

#include <functional>
#include <string>

namespace bruma::platform {

// Watches the system clipboard and reports every piece of text that goes through it,
// on the UI thread. The text goes to the sink and nowhere else: this module keeps
// nothing and writes nothing to disk.
//
// Content that asks not to be monitored is skipped, which is how password managers
// mark what they copy: the "ExcludeClipboardContentFromMonitorProcessing" format,
// and "CanIncludeInClipboardHistory" set to 0.
class ClipboardWatcher {
public:
    using Sink = std::function<void(const std::wstring& text)>;

    ClipboardWatcher() = default;
    ~ClipboardWatcher();
    ClipboardWatcher(const ClipboardWatcher&) = delete;
    ClipboardWatcher& operator=(const ClipboardWatcher&) = delete;

    bool Start(HINSTANCE instance, Sink sink);

    // Puts `text` on the clipboard, replacing what is there. The watcher then reports
    // it like any other copy. False when another app holds the clipboard open.
    static bool SetText(const std::wstring& text);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    // One attempt to read the clipboard; returns false when it was busy, so the caller
    // tries again shortly.
    bool TryRead();

    HWND hwnd_ = nullptr;
    Sink sink_;
    int attempts_ = 0;
};

} // namespace bruma::platform

#include "platform/clipboard.h"

#include <cstring>

#include "core/log.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kClassName[] = L"BrumaClipboard";
constexpr UINT_PTR kRetryTimer = 1;
constexpr UINT kRetryMs = 40;
constexpr int kMaxAttempts = 5;

bool FormatAvailable(const wchar_t* name) {
    const UINT format = RegisterClipboardFormatW(name);
    return format != 0 && IsClipboardFormatAvailable(format) != FALSE;
}

// "CanIncludeInClipboardHistory" is a DWORD: 0 means keep this out of history.
bool ExcludedFromHistory() {
    const UINT format = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    if (format == 0 || !IsClipboardFormatAvailable(format)) return false;
    const HANDLE data = GetClipboardData(format);
    if (!data) return false;
    const void* bytes = GlobalLock(data);
    if (!bytes) return false;
    DWORD value = 1;
    if (GlobalSize(data) >= sizeof(DWORD)) std::memcpy(&value, bytes, sizeof(value));
    GlobalUnlock(data);
    return value == 0;
}

} // namespace

ClipboardWatcher::~ClipboardWatcher() {
    if (!hwnd_) return;
    RemoveClipboardFormatListener(hwnd_);
    DestroyWindow(hwnd_);
}

bool ClipboardWatcher::Start(HINSTANCE instance, Sink sink) {
    if (hwnd_) return true;
    sink_ = std::move(sink);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }
    // A message-only window: it has no presence on screen and only gets messages.
    hwnd_ = CreateWindowExW(0, kClassName, L"BrumaClipboard", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                            instance, this);
    if (!hwnd_) return false;
    if (!AddClipboardFormatListener(hwnd_)) {
        core::Log(L"clipboard: listener failed (%lu)", GetLastError());
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
        return false;
    }
    return true;
}

bool ClipboardWatcher::TryRead() {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return true; // not text: nothing to do
    if (FormatAvailable(L"ExcludeClipboardContentFromMonitorProcessing")) return true;
    if (!OpenClipboard(hwnd_)) return false;

    std::wstring text;
    if (!ExcludedFromHistory()) {
        if (const HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
            if (const auto* chars = static_cast<const wchar_t*>(GlobalLock(data))) {
                // The block can be larger than the string; the string ends at its null.
                const size_t room = GlobalSize(data) / sizeof(wchar_t);
                text.assign(chars, wcsnlen(chars, room));
                GlobalUnlock(data);
            }
        }
    }
    CloseClipboard();
    if (!text.empty() && sink_) sink_(text);
    return true;
}

bool ClipboardWatcher::SetText(const std::wstring& text) {
    // Another app can hold the clipboard for a moment.
    bool opened = false;
    for (int i = 0; i < kMaxAttempts && !opened; ++i) {
        opened = OpenClipboard(nullptr) != FALSE;
        if (!opened) Sleep(20);
    }
    if (!opened) return false;

    bool ok = false;
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    if (const HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        if (void* target = GlobalLock(block)) {
            std::memcpy(target, text.c_str(), bytes);
            GlobalUnlock(block);
            EmptyClipboard();
            // On success the clipboard owns the block; on failure it is still ours.
            ok = SetClipboardData(CF_UNICODETEXT, block) != nullptr;
        }
        if (!ok) GlobalFree(block);
    }
    CloseClipboard();
    return ok;
}

LRESULT CALLBACK ClipboardWatcher::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* self = reinterpret_cast<ClipboardWatcher*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);

    switch (message) {
    case WM_CLIPBOARDUPDATE:
        self->attempts_ = 0;
        if (!self->TryRead()) SetTimer(hwnd, kRetryTimer, kRetryMs, nullptr);
        return 0;
    case WM_TIMER:
        if (wParam != kRetryTimer) break;
        KillTimer(hwnd, kRetryTimer);
        // A clipboard that stays busy is given up on: the next copy will report.
        if (!self->TryRead() && ++self->attempts_ < kMaxAttempts) {
            SetTimer(hwnd, kRetryTimer, kRetryMs, nullptr);
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace bruma::platform

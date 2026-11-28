#include "platform/file_clipboard.h"

#include <windows.h>
#include <oleidl.h>

#include <cstdint>
#include <cstring>

namespace bruma::platform {
namespace {

constexpr std::size_t kHeader = 20; // DROPFILES: pFiles, pt.x, pt.y, fNC, fWide (five 4-byte fields)
constexpr std::size_t kMaxPaths = 100000;

UINT DropEffectFormat() {
    static const UINT format = RegisterClipboardFormatW(L"Preferred DropEffect");
    return format;
}

HGLOBAL GlobalCopy(const void* data, std::size_t size) {
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!memory) return nullptr;
    if (void* target = GlobalLock(memory)) {
        std::memcpy(target, data, size);
        GlobalUnlock(memory);
        return memory;
    }
    GlobalFree(memory);
    return nullptr;
}

// Another program can hold the clipboard for a moment.
bool OpenWithRetry(HWND owner) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (OpenClipboard(owner)) return true;
        Sleep(10);
    }
    return false;
}

std::uint32_t ReadU32(const std::vector<unsigned char>& bytes, std::size_t at) {
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + at, sizeof(value));
    return value;
}

} // namespace

std::vector<unsigned char> BuildDropFiles(const std::vector<std::wstring>& paths) {
    std::size_t chars = 1; // the extra zero that ends the list
    for (const std::wstring& p : paths) chars += p.size() + 1;
    std::vector<unsigned char> bytes(kHeader + chars * sizeof(wchar_t), 0);
    const std::uint32_t header[5] = {static_cast<std::uint32_t>(kHeader), 0, 0, 0, 1 /* fWide */};
    std::memcpy(bytes.data(), header, sizeof(header));
    std::size_t at = kHeader;
    for (const std::wstring& p : paths) {
        std::memcpy(bytes.data() + at, p.c_str(), (p.size() + 1) * sizeof(wchar_t));
        at += (p.size() + 1) * sizeof(wchar_t);
    }
    return bytes;
}

std::vector<std::wstring> ParseDropFiles(const std::vector<unsigned char>& bytes) {
    std::vector<std::wstring> paths;
    if (bytes.size() < kHeader) return paths;
    const std::uint32_t start = ReadU32(bytes, 0);
    const std::uint32_t wide = ReadU32(bytes, 16);
    if (!wide || start < kHeader || start > bytes.size()) return paths;
    const std::size_t chars = (bytes.size() - start) / sizeof(wchar_t);
    std::wstring all(chars, L'\0');
    if (chars) std::memcpy(all.data(), bytes.data() + start, chars * sizeof(wchar_t));
    std::size_t at = 0;
    while (at < all.size() && paths.size() < kMaxPaths) {
        const std::size_t end = all.find(L'\0', at);
        if (end == at) break; // the zero that ends the list
        if (end == std::wstring::npos) break; // no terminator: the last, cut-off path is not trusted
        paths.push_back(all.substr(at, end - at));
        at = end + 1;
    }
    return paths;
}

bool SetFileClipboard(HWND owner, const std::vector<std::wstring>& paths, bool cut) {
    if (paths.empty() || !OpenWithRetry(owner)) return false;
    EmptyClipboard();
    const std::vector<unsigned char> drop = BuildDropFiles(paths);
    bool ok = false;
    if (HGLOBAL files = GlobalCopy(drop.data(), drop.size())) {
        if (SetClipboardData(CF_HDROP, files)) {
            ok = true;
        } else {
            GlobalFree(files);
        }
    }
    const DWORD effect = cut ? DROPEFFECT_MOVE : DROPEFFECT_COPY;
    if (ok) {
        if (HGLOBAL effectData = GlobalCopy(&effect, sizeof(effect))) {
            if (!SetClipboardData(DropEffectFormat(), effectData)) GlobalFree(effectData);
        }
    }
    CloseClipboard();
    return ok;
}

ClipFiles GetFileClipboard(HWND owner) {
    ClipFiles clip;
    if (!OpenWithRetry(owner)) return clip;
    if (IsClipboardFormatAvailable(CF_HDROP)) {
        if (HANDLE data = GetClipboardData(CF_HDROP)) {
            const SIZE_T size = GlobalSize(data);
            if (const void* p = GlobalLock(data)) {
                const unsigned char* b = static_cast<const unsigned char*>(p);
                clip.paths = ParseDropFiles(std::vector<unsigned char>(b, b + size));
                GlobalUnlock(data);
            }
        }
        if (!clip.paths.empty() && IsClipboardFormatAvailable(DropEffectFormat())) {
            if (HANDLE data = GetClipboardData(DropEffectFormat())) {
                if (const DWORD* effect = static_cast<const DWORD*>(GlobalLock(data))) {
                    clip.cut = GlobalSize(data) >= sizeof(DWORD) && (*effect & DROPEFFECT_MOVE) != 0 && (*effect & DROPEFFECT_COPY) == 0;
                    GlobalUnlock(data);
                }
            }
        }
    }
    CloseClipboard();
    return clip;
}

void ClearClipboard(HWND owner) {
    if (!OpenWithRetry(owner)) return;
    EmptyClipboard();
    CloseClipboard();
}

bool SetClipboardText(HWND owner, const std::wstring& text) {
    if (!OpenWithRetry(owner)) return false;
    EmptyClipboard();
    bool ok = false;
    if (HGLOBAL memory = GlobalCopy(text.c_str(), (text.size() + 1) * sizeof(wchar_t))) {
        ok = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
        if (!ok) GlobalFree(memory);
    }
    CloseClipboard();
    return ok;
}

} // namespace bruma::platform

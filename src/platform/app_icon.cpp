#include "platform/app_icon.h"

#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <vector>

namespace bruma::platform {

namespace {

using Microsoft::WRL::ComPtr;

constexpr int kIconPx = 48;

// What the shell hands back is not always premultiplied: old .exe icons arrive with straight alpha
// and a faint plate behind them (alpha under 12 %, e.g. 0x07FFFFFF), which read as premultiplied
// glows into a light square, and some carry a one-pixel frame at the bitmap edge (alpha 0x33).
// A channel above its own alpha can only be straight data, so premultiply those, and drop the
// plate and the frame either way.
void NormaliseAlpha(std::vector<uint8_t>& bgra, int size) {
    constexpr uint8_t kPlateAlpha = 0x20;
    constexpr uint8_t kFrameAlpha = 0x80;
    bool straight = false;
    for (size_t i = 0; i + 3 < bgra.size() && !straight; i += 4) {
        const uint8_t a = bgra[i + 3];
        straight = bgra[i] > a || bgra[i + 1] > a || bgra[i + 2] > a;
    }
    for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
        const uint8_t a = bgra[i + 3];
        const int pixel = static_cast<int>(i / 4);
        const int x = pixel % size;
        const int y = pixel / size;
        const bool ring = x == 0 || y == 0 || x == size - 1 || y == size - 1;
        if (a <= (ring ? kFrameAlpha : kPlateAlpha)) {
            bgra[i] = bgra[i + 1] = bgra[i + 2] = bgra[i + 3] = 0;
        } else if (straight && a < 255) {
            for (int c = 0; c < 3; ++c) bgra[i + c] = static_cast<uint8_t>((bgra[i + c] * a + 127) / 255);
        }
    }
}

std::shared_ptr<const AppIconPixels> FromItem(const std::wstring& parsingName, int px = kIconPx) {
    ComPtr<IShellItemImageFactory> factory;
    if (FAILED(SHCreateItemFromParsingName(parsingName.c_str(), nullptr, IID_PPV_ARGS(&factory)))) return nullptr;
    HBITMAP bitmap = nullptr;
    if (FAILED(factory->GetImage(SIZE{px, px}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap)) || !bitmap) {
        return nullptr;
    }
    BITMAP info{};
    GetObjectW(bitmap, sizeof(info), &info);
    auto pixels = std::make_shared<AppIconPixels>();
    if (info.bmWidth > 0 && info.bmHeight > 0 && info.bmWidth == info.bmHeight) {
        BITMAPINFO header{};
        header.bmiHeader.biSize = sizeof(header.bmiHeader);
        header.bmiHeader.biWidth = info.bmWidth;
        header.bmiHeader.biHeight = -info.bmHeight; // top-down
        header.bmiHeader.biPlanes = 1;
        header.bmiHeader.biBitCount = 32;
        header.bmiHeader.biCompression = BI_RGB;
        pixels->size = info.bmWidth;
        pixels->bgra.resize(static_cast<size_t>(info.bmWidth) * info.bmHeight * 4);
        HDC dc = GetDC(nullptr);
        const int rows = GetDIBits(dc, bitmap, 0, static_cast<UINT>(info.bmHeight), pixels->bgra.data(), &header,
                                   DIB_RGB_COLORS);
        ReleaseDC(nullptr, dc);
        if (rows == 0) pixels.reset();
        else NormaliseAlpha(pixels->bgra, info.bmWidth);
    } else {
        pixels.reset();
    }
    DeleteObject(bitmap);
    return pixels;
}

// The path of a running process whose exe is called `name`, or empty.
std::wstring RunningExe(const std::wstring& name) {
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return {};
    std::wstring found;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Process32FirstW(snapshot, &entry); ok && found.empty(); ok = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, name.c_str()) != 0) continue;
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) continue;
        wchar_t path[MAX_PATH * 2];
        DWORD length = static_cast<DWORD>(std::size(path));
        if (QueryFullProcessImageNameW(process, 0, path, &length)) found.assign(path, length);
        CloseHandle(process);
    }
    CloseHandle(snapshot);
    return found;
}

bool EndsWithExe(const std::wstring& id) {
    return id.size() > 4 && _wcsicmp(id.c_str() + id.size() - 4, L".exe") == 0;
}

} // namespace

void NormaliseIconAlpha(std::vector<unsigned char>& bgra, int size) { NormaliseAlpha(bgra, size); }

std::shared_ptr<const AppIconPixels> AppIconForItem(const std::wstring& parsingName, int px) { return FromItem(parsingName, px); }

std::shared_ptr<const AppIconPixels> AppIconFor(const std::wstring& sourceId) {
    static std::map<std::wstring, std::shared_ptr<const AppIconPixels>> cache;
    const auto cached = cache.find(sourceId);
    if (cached != cache.end()) return cached->second;

    std::shared_ptr<const AppIconPixels> icon = FromItem(L"shell:AppsFolder\\" + sourceId);
    if (!icon && EndsWithExe(sourceId)) {
        const std::wstring path = RunningExe(sourceId);
        if (!path.empty()) icon = FromItem(path);
    }
    cache[sourceId] = icon;
    return icon;
}

} // namespace bruma::platform

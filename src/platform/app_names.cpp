#include "platform/app_names.h"

#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <atomic>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "core/names.h"
#include "platform/app_index.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kAppsFolder[] = L"shell:AppsFolder\\";

std::wstring Lower(std::wstring text) {
    for (wchar_t& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

std::mutex gLock;
std::unordered_map<std::wstring, std::wstring> gStartMenu; // lower-case exe path -> Start menu name
std::unordered_map<std::wstring, std::wstring> gCache;     // entry -> name, "" when nothing is known
std::atomic<bool> gStartMenuStarted{false};

void LoadStartMenu() {
    std::vector<AppEntry> apps = EnumerateApps();
    std::lock_guard<std::mutex> guard(gLock);
    for (const AppEntry& app : apps) {
        if (!app.packaged && !app.target.empty() && !app.name.empty()) gStartMenu.emplace(Lower(app.target), app.name);
    }
    gCache.clear(); // names found while the list was loading may now have a better one
}

std::wstring VersionString(const std::vector<BYTE>& data, const wchar_t* name) {
    struct Translation {
        WORD language;
        WORD codePage;
    };
    Translation* translations = nullptr;
    UINT size = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<LPVOID*>(&translations), &size) ||
        size < sizeof(Translation)) {
        return {};
    }
    wchar_t query[96];
    swprintf_s(query, L"\\StringFileInfo\\%04x%04x\\%ls", translations[0].language, translations[0].codePage, name);
    wchar_t* value = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), query, reinterpret_cast<LPVOID*>(&value), &length) || !value) return {};
    return value;
}

std::wstring FromVersionInfo(const std::wstring& exePath) {
    const DWORD size = GetFileVersionInfoSizeW(exePath.c_str(), nullptr);
    if (size == 0) return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(exePath.c_str(), 0, size, data.data())) return {};
    const size_t slash = exePath.find_last_of(L"\\/");
    std::wstring stem = slash == std::wstring::npos ? exePath : exePath.substr(slash + 1);
    if (stem.size() > 4) stem.resize(stem.size() - 4);
    return core::PickAppName(VersionString(data, L"ProductName"), VersionString(data, L"FileDescription"), stem);
}

std::wstring FromShell(const std::wstring& parsing) {
    Microsoft::WRL::ComPtr<IShellItem> item;
    if (FAILED(SHCreateItemFromParsingName(parsing.c_str(), nullptr, IID_PPV_ARGS(&item)))) return {};
    PWSTR text = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &text)) || !text) return {};
    std::wstring name = text;
    CoTaskMemFree(text);
    return name;
}

} // namespace

std::wstring AppNameFor(const std::wstring& entry) {
    if (entry.empty()) return {};
    if (!gStartMenuStarted.exchange(true)) std::thread(LoadStartMenu).detach();

    {
        std::lock_guard<std::mutex> guard(gLock);
        const auto cached = gCache.find(entry);
        if (cached != gCache.end()) return cached->second;
        const auto listed = gStartMenu.find(Lower(entry));
        if (listed != gStartMenu.end()) return gCache[entry] = listed->second;
    }

    std::wstring name;
    if (entry.size() > wcslen(kAppsFolder) && Lower(entry.substr(0, wcslen(kAppsFolder))) == Lower(kAppsFolder)) {
        name = FromShell(entry);
    } else {
        name = FromVersionInfo(entry);
    }
    std::lock_guard<std::mutex> guard(gLock);
    gCache[entry] = name; // LoadStartMenu drops these once the Start menu list has arrived
    return name;
}

} // namespace bruma::platform

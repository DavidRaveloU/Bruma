#include "platform/app_index.h"

#include <windows.h>
#include <propsys.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>
#include <set>

#include "core/app_meta.h"
#include "core/log.h"
#include "core/spotlight_match.h"

namespace bruma::platform {

namespace {

using Microsoft::WRL::ComPtr;

constexpr size_t kMaxManifestBytes = 256 * 1024;
constexpr size_t kMaxDescription = 160;

std::wstring DisplayName(IShellItem* item, SIGDN kind) {
    PWSTR text = nullptr;
    std::wstring out;
    if (SUCCEEDED(item->GetDisplayName(kind, &text)) && text) out = text;
    CoTaskMemFree(text);
    return out;
}

// A shell property by its canonical name ("System.Link.TargetParsingPath"), or "".
std::wstring ItemString(IShellItem2* item, const wchar_t* canonicalName) {
    PROPERTYKEY key{};
    if (FAILED(PSGetPropertyKeyFromName(canonicalName, &key))) return {};
    PWSTR text = nullptr;
    std::wstring out;
    if (SUCCEEDED(item->GetString(key, &text)) && text) out = text;
    CoTaskMemFree(text);
    return out;
}

bool EndsWithNoCase(const std::wstring& text, const wchar_t* suffix) {
    const size_t n = wcslen(suffix);
    return text.size() >= n && _wcsicmp(text.c_str() + text.size() - n, suffix) == 0;
}

std::wstring ExpandEnv(const std::wstring& text) {
    if (text.find(L'%') == std::wstring::npos) return text;
    wchar_t buffer[MAX_PATH * 2];
    const DWORD n = ExpandEnvironmentStringsW(text.c_str(), buffer, static_cast<DWORD>(std::size(buffer)));
    return n > 0 && n <= std::size(buffer) ? std::wstring(buffer) : text;
}

// A path as a shortcut stores it: quoted, with variables, short names. Made canonical so the
// same program reached two ways compares equal.
std::wstring CanonicalPath(std::wstring path) {
    while (!path.empty() && std::iswspace(path.front())) path.erase(path.begin());
    while (!path.empty() && std::iswspace(path.back())) path.pop_back();
    if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"') path = path.substr(1, path.size() - 2);
    path = ExpandEnv(path);
    wchar_t buffer[MAX_PATH * 2];
    const DWORD n = GetLongPathNameW(path.c_str(), buffer, static_cast<DWORD>(std::size(buffer)));
    return n > 0 && n < std::size(buffer) ? std::wstring(buffer) : path;
}

bool LooksLikeFilePath(const std::wstring& path) {
    const bool drive = path.size() >= 3 && std::iswalpha(path[0]) && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/');
    return drive || path.rfind(L"\\\\", 0) == 0;
}

// A classic app's id is "{KnownFolderGUID}\rest" (a Start menu shortcut) or a full path.
std::wstring PathFromId(const std::wstring& id) {
    if (!id.empty() && id.front() == L'{') {
        const size_t close = id.find(L'}');
        GUID folder{};
        if (close == std::wstring::npos || FAILED(CLSIDFromString(id.substr(0, close + 1).c_str(), &folder))) return {};
        PWSTR base = nullptr;
        std::wstring out;
        if (SUCCEEDED(SHGetKnownFolderPath(folder, 0, nullptr, &base)) && base) out = std::wstring(base) + id.substr(close + 1);
        CoTaskMemFree(base);
        return out;
    }
    return LooksLikeFilePath(id) ? id : std::wstring();
}

struct LinkInfo {
    std::wstring target;
    std::wstring args;
    std::wstring description;
    std::wstring iconPath;
    int iconIndex = 0;
};

// What a .lnk says. Used for the parts the shell's own properties do not give (the comment, the
// icon) and as the way to a target when they give none (shortcuts advertised by an installer).
LinkInfo ReadLink(const std::wstring& path) {
    LinkInfo info;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
        FAILED(link.As(&file)) || FAILED(file->Load(path.c_str(), STGM_READ))) {
        return info;
    }
    wchar_t buffer[INFOTIPSIZE];
    buffer[0] = 0;
    if (SUCCEEDED(link->GetPath(buffer, MAX_PATH, nullptr, SLGP_RAWPATH))) info.target = buffer;
    buffer[0] = 0;
    if (SUCCEEDED(link->GetArguments(buffer, INFOTIPSIZE))) info.args = buffer;
    buffer[0] = 0;
    if (SUCCEEDED(link->GetDescription(buffer, INFOTIPSIZE))) info.description = buffer;
    buffer[0] = 0;
    if (SUCCEEDED(link->GetIconLocation(buffer, MAX_PATH, &info.iconIndex))) info.iconPath = buffer;
    return info;
}

// The description a program carries in its version resource ("Node.js JavaScript Runtime").
std::wstring ReadFileDescription(const std::wstring& path) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (size == 0 || size > (4u << 20)) return {};
    std::vector<BYTE> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};

    struct Translation {
        WORD language;
        WORD codePage;
    };
    std::vector<Translation> tries;
    Translation* found = nullptr;
    UINT length = 0;
    if (VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&found), &length) && found) {
        for (UINT i = 0; i < length / sizeof(Translation); ++i) tries.push_back(found[i]);
    }
    tries.push_back({0x0409, 0x04B0}); // English, Unicode: where most files keep it when they list no translation
    tries.push_back({0x0409, 0x04E4});

    for (const Translation& t : tries) {
        wchar_t sub[64];
        swprintf_s(sub, L"\\StringFileInfo\\%04x%04x\\FileDescription", static_cast<unsigned>(t.language),
                   static_cast<unsigned>(t.codePage));
        wchar_t* text = nullptr;
        UINT n = 0;
        if (VerQueryValueW(data.data(), sub, reinterpret_cast<void**>(&text), &n) && text && n > 1) return std::wstring(text);
    }
    return {};
}

// One line, trimmed, not longer than a row can use.
std::wstring TidyDescription(std::wstring text, const std::wstring& name) {
    for (wchar_t& c : text) {
        if (c < 32) c = L' ';
    }
    while (!text.empty() && text.front() == L' ') text.erase(text.begin());
    while (!text.empty() && text.back() == L' ') text.pop_back();
    if (text.size() > kMaxDescription) text = text.substr(0, kMaxDescription);
    // "Notepad" described as "Notepad" says nothing.
    if (core::Fold(text) == core::Fold(name)) return {};
    return text;
}

// A packaged app's description: the manifest's, with "ms-resource:" references resolved through the
// package's resource index.
std::wstring PackagedDescription(const AppEntry& app) {
    const std::wstring xml = ReadPackageManifest(app.installPath);
    if (xml.empty()) return {};
    const size_t bang = app.id.find(L'!');
    const std::wstring appId = bang == std::wstring::npos ? std::wstring() : app.id.substr(bang + 1);
    const std::wstring raw = core::ParseManifest(xml, appId).description;
    if (raw.empty()) return {};
    const std::wstring reference = core::ResourceName(raw);
    if (reference.empty()) return raw;
    if (app.packageFullName.empty()) return {};
    // The short form resolves for most packages; some only answer to the full resource path.
    const std::wstring package = app.packageFullName.substr(0, app.packageFullName.find(L'_'));
    std::vector<std::wstring> forms{L"ms-resource:" + reference};
    if (reference.find(L'/') == std::wstring::npos) {
        forms.push_back(L"ms-resource://" + package + L"/resources/" + reference);
        forms.push_back(L"ms-resource://" + package + L"/" + reference);
    }
    for (const std::wstring& form : forms) {
        const std::wstring source = L"@{" + app.packageFullName + L"?" + form + L"}";
        wchar_t resolved[512];
        resolved[0] = 0;
        const HRESULT hr = SHLoadIndirectString(source.c_str(), resolved, static_cast<UINT>(std::size(resolved)), nullptr);
        if (SUCCEEDED(hr) && resolved[0]) return resolved;
    }
    return {};
}

std::wstring Utf8ToWide(const std::string& bytes) {
    size_t skip = bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF && static_cast<unsigned char>(bytes[1]) == 0xBB &&
                          static_cast<unsigned char>(bytes[2]) == 0xBF
                      ? 3
                      : 0;
    const int n = MultiByteToWideChar(CP_UTF8, 0, bytes.data() + skip, static_cast<int>(bytes.size() - skip), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data() + skip, static_cast<int>(bytes.size() - skip), out.data(), n);
    return out;
}

// The key two entries share when they open the same thing: the package for a Store app, the
// program and its arguments for a classic one (arguments matter: every Chromium web app runs
// the same exe). Never the name.
std::wstring Identity(const AppEntry& app) {
    if (app.packaged) return L"package:" + core::Fold(app.id);
    if (!app.target.empty()) return L"target:" + core::Fold(app.target) + L"|" + core::Fold(app.args);
    return L"id:" + core::Fold(app.id);
}

} // namespace

std::wstring ReadPackageManifest(const std::wstring& installPath) {
    if (installPath.empty()) return {};
    const std::wstring path = installPath + L"\\AppxManifest.xml";
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    std::wstring out;
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && static_cast<size_t>(size.QuadPart) <= kMaxManifestBytes) {
        std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
        DWORD read = 0;
        if (ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr)) {
            bytes.resize(read);
            out = Utf8ToWide(bytes);
        }
    }
    CloseHandle(file);
    return out;
}

std::vector<AppEntry> EnumerateApps() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    std::vector<AppEntry> apps;
    {
        ComPtr<IShellItem> folder;
        ComPtr<IEnumShellItems> children;
        if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&folder))) &&
            SUCCEEDED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&children)))) {
            std::set<std::wstring> seen;
            ComPtr<IShellItem> item;
            ULONG fetched = 0;
            while (children->Next(1, &item, &fetched) == S_OK && fetched == 1) {
                ComPtr<IShellItem2> item2;
                item.As(&item2);

                AppEntry entry;
                entry.name = DisplayName(item.Get(), SIGDN_NORMALDISPLAY);
                // The name relative to the apps folder is the app's id (an AUMID, or a path for
                // old shortcuts); prefixed, it is something the shell can open and draw.
                entry.id = DisplayName(item.Get(), SIGDN_PARENTRELATIVEPARSING);
                item.Reset();
                if (entry.name.empty() || entry.id.empty()) continue;
                entry.parsing = L"shell:AppsFolder\\" + entry.id;
                entry.packaged = core::IsPackagedId(entry.id);

                if (entry.packaged) {
                    if (item2) {
                        entry.installPath = ItemString(item2.Get(), L"System.AppUserModel.PackageInstallPath");
                        entry.packageFullName = ItemString(item2.Get(), L"System.AppUserModel.PackageFullName");
                    }
                } else {
                    const std::wstring shortcut = PathFromId(entry.id);
                    std::wstring target;
                    std::wstring args;
                    if (item2) {
                        target = ItemString(item2.Get(), L"System.Link.TargetParsingPath");
                        args = ItemString(item2.Get(), L"System.Link.Arguments");
                    }
                    LinkInfo link;
                    if (EndsWithNoCase(shortcut, L".lnk")) link = ReadLink(shortcut);
                    // Advertised shortcuts (old installers) give the shell no target; the file does.
                    if (target.empty()) target = link.target;
                    if (args.empty()) args = link.args;
                    if (target.empty() && EndsWithNoCase(shortcut, L".exe")) target = shortcut;
                    entry.target = CanonicalPath(target);
                    entry.args = args;
                    entry.iconPath = link.iconPath.empty() ? std::wstring() : ExpandEnv(link.iconPath);
                    entry.iconIndex = link.iconIndex;
                    entry.description = link.description;

                    // A shortcut left behind by an uninstall.
                    if (LooksLikeFilePath(entry.target) && GetFileAttributesW(entry.target.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
                    if (core::IsUtilityShortcut(entry.name, entry.target, entry.args, entry.id)) continue;
                    if (entry.description.empty() && LooksLikeFilePath(entry.target)) {
                        entry.description = ReadFileDescription(entry.target);
                    }
                }
                if (entry.packaged) entry.description = PackagedDescription(entry);
                entry.description = TidyDescription(std::move(entry.description), entry.name);

                // The same program can be listed twice (a shortcut in two folders).
                if (!seen.insert(Identity(entry)).second) continue;
                apps.push_back(std::move(entry));
            }
        } else {
            core::Log(L"app index: the apps folder could not be listed");
        }
    }
    std::sort(apps.begin(), apps.end(), [](const AppEntry& a, const AppEntry& b) {
        return core::Fold(a.name) < core::Fold(b.name);
    });
    if (SUCCEEDED(com)) CoUninitialize();
    return apps;
}

bool LaunchApp(const std::wstring& parsing) {
    // "shell:AppsFolder\..." is not a path; ShellExecute understands it, and runs the app's
    // own default verb the way Start does.
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", parsing.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    const bool ok = reinterpret_cast<INT_PTR>(result) > 32;
    if (!ok) core::Log(L"app index: could not start an app (%Id)", reinterpret_cast<INT_PTR>(result));
    return ok;
}

} // namespace bruma::platform

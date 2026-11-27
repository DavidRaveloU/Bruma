#include "platform/app_index.h"

#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <set>

#include "core/log.h"
#include "core/spotlight_match.h"

namespace bruma::platform {

namespace {

using Microsoft::WRL::ComPtr;

std::wstring DisplayName(IShellItem* item, SIGDN kind) {
    PWSTR text = nullptr;
    std::wstring out;
    if (SUCCEEDED(item->GetDisplayName(kind, &text)) && text) out = text;
    CoTaskMemFree(text);
    return out;
}

} // namespace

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
                AppEntry entry;
                entry.name = DisplayName(item.Get(), SIGDN_NORMALDISPLAY);
                // The name relative to the apps folder is the app's id (an AUMID, or a path for
                // old shortcuts); prefixed, it is something the shell can open and draw.
                const std::wstring relative = DisplayName(item.Get(), SIGDN_PARENTRELATIVEPARSING);
                item.Reset();
                if (entry.name.empty() || relative.empty()) continue;
                entry.parsing = L"shell:AppsFolder\\" + relative;
                // The same app can be listed twice (a shortcut in two folders).
                if (!seen.insert(core::Fold(entry.name) + L"|" + entry.parsing).second) continue;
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

std::shared_ptr<const AppIconPixels> LoadAppIcon(const std::wstring& parsing, int px) {
    return AppIconForItem(parsing, px);
}

} // namespace bruma::platform

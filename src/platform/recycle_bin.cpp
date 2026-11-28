#include "platform/recycle_bin.h"

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <cwctype>

namespace bruma::platform {
namespace {

using Microsoft::WRL::ComPtr;

// The properties the Recycle Bin gives each item: the folder it was deleted from and when.
const PROPERTYKEY kDisplacedFrom = {{0x9B174B33, 0x40FF, 0x11D2, {0xA2, 0x7E, 0x00, 0xC0, 0x4F, 0xC3, 0x08, 0x71}}, 2};
const PROPERTYKEY kDisplacedDate = {{0x9B174B33, 0x40FF, 0x11D2, {0xA2, 0x7E, 0x00, 0xC0, 0x4F, 0xC3, 0x08, 0x71}}, 3};

OpResult Fail(HRESULT hr, std::wstring error) {
    OpResult r;
    r.ok = false;
    r.hr = hr;
    r.error = std::move(error);
    return r;
}

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

std::wstring TrimSlashes(std::wstring s) {
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}

std::wstring Property(IShellItem2* item, REFPROPERTYKEY key) {
    PWSTR text = nullptr;
    std::wstring out;
    if (SUCCEEDED(item->GetString(key, &text)) && text) out = text;
    CoTaskMemFree(text);
    return out;
}

std::wstring Name(IShellItem* item, SIGDN kind) {
    PWSTR text = nullptr;
    std::wstring out;
    if (SUCCEEDED(item->GetDisplayName(kind, &text)) && text) out = text;
    CoTaskMemFree(text);
    return out;
}

} // namespace

OpResult RestoreFromRecycleBin(const std::wstring& originalPath, HWND owner) {
    const std::size_t cut = originalPath.find_last_of(L'\\');
    if (cut == std::wstring::npos) return Fail(E_INVALIDARG, L"That path cannot be restored");
    std::wstring folderText = originalPath.substr(0, cut);
    if (folderText.size() == 2 && folderText[1] == L':') folderText += L'\\'; // a drive root: the bin writes "C:\"
    const std::wstring folder = Lower(TrimSlashes(folderText));
    const std::wstring leaf = Lower(originalPath.substr(cut + 1));

    ComPtr<IShellItem> bin;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(bin.GetAddressOf())))) {
        return Fail(E_FAIL, L"The Recycle Bin could not be opened");
    }
    ComPtr<IEnumShellItems> items;
    if (FAILED(bin->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(items.GetAddressOf())))) {
        return Fail(E_FAIL, L"The Recycle Bin could not be read");
    }

    ComPtr<IShellItem> best;
    FILETIME bestDate{};
    ComPtr<IShellItem> child;
    ULONG fetched = 0;
    while (items->Next(1, child.ReleaseAndGetAddressOf(), &fetched) == S_OK && fetched == 1) {
        ComPtr<IShellItem2> item2;
        if (FAILED(child.As(&item2))) continue;
        if (Lower(TrimSlashes(Property(item2.Get(), kDisplacedFrom))) != folder) continue;
        // The bin shows the original full path as the name; its last part is the name the item had.
        const std::wstring shown = Name(child.Get(), SIGDN_NORMALDISPLAY);
        // With "hide extensions" on, the shown name has none; the item's own file name (an $R id) keeps it.
        const std::wstring shownLeaf = Lower(shown.substr(shown.find_last_of(L'\\') + 1));
        const std::wstring stored = Name(child.Get(), SIGDN_PARENTRELATIVEPARSING);
        const std::size_t dot = stored.find_last_of(L'.');
        const std::wstring withExtension = dot == std::wstring::npos ? shownLeaf : shownLeaf + Lower(stored.substr(dot));
        if (shownLeaf != leaf && withExtension != leaf) continue;
        FILETIME date{};
        item2->GetFileTime(kDisplacedDate, &date);
        if (!best || CompareFileTime(&date, &bestDate) > 0) {
            best = child;
            bestDate = date;
        }
    }
    if (!best) return Fail(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), L"It is no longer in the Recycle Bin");

    ComPtr<IContextMenu> menu;
    if (FAILED(best->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(menu.GetAddressOf())))) {
        return Fail(E_FAIL, L"The item could not be restored");
    }
    HMENU hidden = CreatePopupMenu(); // the shell wants a menu to build its commands into; nothing is shown
    if (!hidden) return Fail(E_FAIL, L"The item could not be restored");
    OpResult result;
    result.ok = false;
    if (SUCCEEDED(menu->QueryContextMenu(hidden, 0, 1, 0x7FFF, CMF_NORMAL))) {
        CMINVOKECOMMANDINFO invoke{};
        invoke.cbSize = sizeof(invoke);
        invoke.hwnd = owner;
        invoke.lpVerb = "undelete";
        invoke.nShow = SW_SHOWNORMAL;
        const HRESULT hr = menu->InvokeCommand(&invoke);
        result.hr = hr;
        result.ok = SUCCEEDED(hr);
        if (!result.ok) result.error = L"Windows could not restore it";
    } else {
        result.error = L"The item could not be restored";
    }
    DestroyMenu(hidden);
    return result;
}

} // namespace bruma::platform

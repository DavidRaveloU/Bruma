#include "platform/recycle_bin.h"

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <cwctype>

#include "core/i18n.h"

namespace bruma::platform {
using core::i18n::Tr;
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

// The name the item had. The bin shows the original full path as the name, and drops the extension
// when Explorer hides known ones; the item's own file name (an $R id) keeps the extension.
std::wstring OriginalLeaf(IShellItem* item) {
    const std::wstring shown = Name(item, SIGDN_NORMALDISPLAY);
    std::wstring leaf = shown.substr(shown.find_last_of(L'\\') + 1);
    std::wstring stored = Name(item, SIGDN_PARENTRELATIVEPARSING); // a full path inside "$Recycle.Bin"
    stored = stored.substr(stored.find_last_of(L'\\') + 1);
    const std::size_t dot = stored.find_last_of(L'.');
    if (dot != std::wstring::npos) {
        const std::wstring extension = stored.substr(dot);
        if (Lower(leaf.size() >= extension.size() ? leaf.substr(leaf.size() - extension.size()) : L"") != Lower(extension)) leaf += extension;
    }
    return leaf;
}

ComPtr<IEnumShellItems> OpenBin() {
    ComPtr<IShellItem> bin;
    ComPtr<IEnumShellItems> items;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(bin.GetAddressOf())))) {
        bin->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(items.GetAddressOf()));
    }
    return items;
}

const PROPERTYKEY kItemSize = {{0xB725F130, 0x47EF, 0x101A, {0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC}}, 12};

} // namespace

std::vector<core::FsEntry> ListRecycleBin() {
    std::vector<core::FsEntry> out;
    const ComPtr<IEnumShellItems> items = OpenBin();
    if (!items) return out;
    ComPtr<IShellItem> child;
    ULONG fetched = 0;
    while (items->Next(1, child.ReleaseAndGetAddressOf(), &fetched) == S_OK && fetched == 1) {
        ComPtr<IShellItem2> item2;
        if (FAILED(child.As(&item2))) continue;
        core::FsEntry e;
        e.name = OriginalLeaf(child.Get());
        e.origin = TrimSlashes(Property(item2.Get(), kDisplacedFrom));
        SFGAOF attrs = 0; // a .zip is a folder to the shell but a file to us: it also has the stream attribute
        e.dir = SUCCEEDED(child->GetAttributes(SFGAO_FOLDER | SFGAO_STREAM, &attrs)) && (attrs & SFGAO_FOLDER) && !(attrs & SFGAO_STREAM);
        ULONGLONG size = 0;
        if (SUCCEEDED(item2->GetUInt64(kItemSize, &size))) e.size = size;
        FILETIME date{};
        if (SUCCEEDED(item2->GetFileTime(kDisplacedDate, &date))) e.modified = static_cast<long long>((static_cast<ULONGLONG>(date.dwHighDateTime) << 32) | date.dwLowDateTime);
        if (!e.name.empty()) out.push_back(std::move(e));
    }
    return out;
}

OpResult EmptyRecycleBin(HWND owner) {
    const HRESULT hr = SHEmptyRecycleBinW(owner, nullptr, 0); // the shell asks and shows progress
    OpResult r;
    r.hr = hr;
    r.ok = SUCCEEDED(hr);
    if (!r.ok) r.error = Tr(L"The Recycle Bin could not be emptied");
    return r;
}

OpResult RestoreFromRecycleBin(const std::wstring& originalPath, HWND owner) {
    const std::size_t cut = originalPath.find_last_of(L'\\');
    if (cut == std::wstring::npos) return Fail(E_INVALIDARG, Tr(L"That path cannot be restored"));
    std::wstring folderText = originalPath.substr(0, cut);
    if (folderText.size() == 2 && folderText[1] == L':') folderText += L'\\'; // a drive root: the bin writes "C:\"
    const std::wstring folder = Lower(TrimSlashes(folderText));
    const std::wstring leaf = Lower(originalPath.substr(cut + 1));

    ComPtr<IShellItem> bin;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(bin.GetAddressOf())))) {
        return Fail(E_FAIL, Tr(L"The Recycle Bin could not be opened"));
    }
    ComPtr<IEnumShellItems> items;
    if (FAILED(bin->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(items.GetAddressOf())))) {
        return Fail(E_FAIL, Tr(L"The Recycle Bin could not be read"));
    }

    ComPtr<IShellItem> best;
    FILETIME bestDate{};
    ComPtr<IShellItem> child;
    ULONG fetched = 0;
    while (items->Next(1, child.ReleaseAndGetAddressOf(), &fetched) == S_OK && fetched == 1) {
        ComPtr<IShellItem2> item2;
        if (FAILED(child.As(&item2))) continue;
        if (Lower(TrimSlashes(Property(item2.Get(), kDisplacedFrom))) != folder) continue;
        if (Lower(OriginalLeaf(child.Get())) != leaf) continue;
        FILETIME date{};
        item2->GetFileTime(kDisplacedDate, &date);
        if (!best || CompareFileTime(&date, &bestDate) > 0) {
            best = child;
            bestDate = date;
        }
    }
    if (!best) return Fail(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), Tr(L"It is no longer in the Recycle Bin"));

    ComPtr<IContextMenu> menu;
    if (FAILED(best->BindToHandler(nullptr, BHID_SFUIObject, IID_PPV_ARGS(menu.GetAddressOf())))) {
        return Fail(E_FAIL, Tr(L"The item could not be restored"));
    }
    HMENU hidden = CreatePopupMenu(); // the shell wants a menu to build its commands into; nothing is shown
    if (!hidden) return Fail(E_FAIL, Tr(L"The item could not be restored"));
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
        if (!result.ok) result.error = Tr(L"Windows could not restore it");
    } else {
        result.error = Tr(L"The item could not be restored");
    }
    DestroyMenu(hidden);
    return result;
}

} // namespace bruma::platform

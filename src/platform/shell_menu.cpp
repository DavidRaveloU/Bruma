#include "platform/shell_menu.h"

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <cwctype>

namespace bruma::platform {
namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT kFirstCommand = 1;
constexpr UINT kLastCommand = 0x7FFF;

// The menu the owner window must pass messages to while it is open (the UI thread has one at a time).
thread_local IContextMenu2* g_menu2 = nullptr;
thread_local IContextMenu3* g_menu3 = nullptr;

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

struct Pidls {
    std::vector<PIDLIST_ABSOLUTE> absolute;
    ~Pidls() {
        for (PIDLIST_ABSOLUTE id : absolute) CoTaskMemFree(id);
    }
};

} // namespace

std::wstring ShowShellMenu(HWND owner, const std::vector<std::wstring>& paths, long x, long y, bool extended,
                           const std::vector<std::wstring>& handled) {
    if (paths.empty()) return L"";
    Pidls ids;
    for (const std::wstring& p : paths) {
        PIDLIST_ABSOLUTE id = nullptr;
        if (SUCCEEDED(SHParseDisplayName(p.c_str(), nullptr, &id, 0, nullptr)) && id) ids.absolute.push_back(id);
    }
    if (ids.absolute.empty()) return L"";

    // The items all live in one folder: bind to the first one's parent and take each item's last id.
    ComPtr<IShellFolder> parent;
    if (FAILED(SHBindToParent(ids.absolute.front(), IID_PPV_ARGS(parent.GetAddressOf()), nullptr))) return L"";
    std::vector<PCUITEMID_CHILD> children;
    for (PIDLIST_ABSOLUTE id : ids.absolute) children.push_back(ILFindLastID(id));

    ComPtr<IContextMenu> menu;
    if (FAILED(parent->GetUIObjectOf(owner, static_cast<UINT>(children.size()), children.data(), IID_IContextMenu, nullptr,
                                     reinterpret_cast<void**>(menu.GetAddressOf()))) ||
        !menu) {
        return L"";
    }

    HMENU popup = CreatePopupMenu();
    if (!popup) return L"";
    const UINT flags = CMF_NORMAL | CMF_CANRENAME | (extended ? CMF_EXTENDEDVERBS : 0);
    if (FAILED(menu->QueryContextMenu(popup, 0, kFirstCommand, kLastCommand, flags))) {
        DestroyMenu(popup);
        return L"";
    }
    ComPtr<IContextMenu2> menu2;
    ComPtr<IContextMenu3> menu3;
    menu.As(&menu2);
    menu.As(&menu3);
    g_menu2 = menu2.Get();
    g_menu3 = menu3.Get();

    const UINT chosen = static_cast<UINT>(TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, owner, nullptr));
    g_menu2 = nullptr;
    g_menu3 = nullptr;

    std::wstring verb;
    if (chosen >= kFirstCommand) {
        const UINT index = chosen - kFirstCommand;
        wchar_t name[128] = {};
        if (SUCCEEDED(menu->GetCommandString(index, GCS_VERBW, nullptr, reinterpret_cast<char*>(name), 128))) verb = Lower(name);
        const bool ours = !verb.empty() && std::find(handled.begin(), handled.end(), verb) != handled.end();
        if (!ours) {
            CMINVOKECOMMANDINFOEX invoke{};
            invoke.cbSize = sizeof(invoke);
            invoke.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE | (GetKeyState(VK_CONTROL) < 0 ? CMIC_MASK_CONTROL_DOWN : 0) |
                           (GetKeyState(VK_SHIFT) < 0 ? CMIC_MASK_SHIFT_DOWN : 0);
            invoke.hwnd = owner;
            invoke.lpVerb = MAKEINTRESOURCEA(index);
            invoke.lpVerbW = MAKEINTRESOURCEW(index);
            invoke.nShow = SW_SHOWNORMAL;
            invoke.ptInvoke = {x, y};
            menu->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO*>(&invoke));
            verb.clear();
        }
    }
    DestroyMenu(popup);
    return verb;
}

bool ForwardShellMenuMessage(unsigned message, std::uintptr_t wParam, std::intptr_t lParam, std::intptr_t* result) {
    if (!g_menu2 && !g_menu3) return false;
    switch (message) {
    case WM_INITMENUPOPUP:
    case WM_DRAWITEM:
    case WM_MEASUREITEM:
    case WM_MENUCHAR: {
        LRESULT answer = 0;
        if (g_menu3) {
            if (FAILED(g_menu3->HandleMenuMsg2(message, wParam, lParam, &answer))) return false;
        } else if (message == WM_MENUCHAR || FAILED(g_menu2->HandleMenuMsg(message, wParam, lParam))) {
            return false;
        }
        *result = (message == WM_DRAWITEM || message == WM_MEASUREITEM) ? TRUE : static_cast<std::intptr_t>(answer);
        return true;
    }
    default: return false;
    }
}

} // namespace bruma::platform

#include "platform/shell_menu.h"

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <cwctype>


namespace bruma::platform {
namespace {

using Microsoft::WRL::ComPtr;

constexpr UINT kFirstCommand = 1;
constexpr UINT kLastCommand = 0x7FFF;
constexpr int kMaxDepth = 3; // submenus inside submenus: past this a menu is not worth reading

std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

// "&Open\tEnter" becomes "Open": the accelerator mark and the hotkey text are the menu's own.
std::wstring Clean(const std::wstring& raw) {
    std::wstring out;
    for (size_t i = 0; i < raw.size() && raw[i] != L'\t'; ++i) {
        if (raw[i] == L'&' && i + 1 < raw.size()) ++i; // "&&" is a real ampersand, "&x" an access key
        out += raw[i];
    }
    return out;
}

struct Pidls {
    std::vector<PIDLIST_ABSOLUTE> absolute;
    ~Pidls() {
        for (PIDLIST_ABSOLUTE id : absolute) CoTaskMemFree(id);
    }
};

// No separator first, last or twice in a row, and none left beside a submenu that came out empty.
void Tidy(std::vector<ShellMenuItem>& items) {
    std::vector<ShellMenuItem> out;
    for (ShellMenuItem& item : items) {
        if (item.separator && (out.empty() || out.back().separator)) continue;
        out.push_back(std::move(item));
    }
    while (!out.empty() && out.back().separator) out.pop_back();
    items = std::move(out);
}

} // namespace

struct ShellMenu::Impl {
    ComPtr<IContextMenu> menu;
    ComPtr<IContextMenu2> menu2;
    ComPtr<IContextMenu3> menu3;
    HMENU popup = nullptr;
    HWND owner = nullptr;
    std::vector<ShellMenuItem> items;

    ~Impl() {
        if (popup) DestroyMenu(popup);
    }

    void Read(HMENU from, std::vector<ShellMenuItem>& out, int depth) {
        const int count = GetMenuItemCount(from);
        for (int i = 0; i < count; ++i) {
            MENUITEMINFOW info{};
            info.cbSize = sizeof(info);
            info.fMask = MIIM_FTYPE | MIIM_ID | MIIM_STATE | MIIM_SUBMENU | MIIM_STRING;
            if (!GetMenuItemInfoW(from, static_cast<UINT>(i), TRUE, &info)) continue; // sized call: the string comes next
            ShellMenuItem item;
            if (info.fType & MFT_SEPARATOR) {
                item.separator = true;
                out.push_back(std::move(item));
                continue;
            }
            std::wstring text(info.cch, L'\0');
            if (info.cch > 0) {
                info.dwTypeData = text.data();
                info.cch += 1;
                GetMenuItemInfoW(from, static_cast<UINT>(i), TRUE, &info);
                text.resize(wcslen(text.c_str()));
            }
            item.label = Clean(text);
            item.disabled = (info.fState & (MFS_DISABLED | MFS_GRAYED)) != 0;
            item.id = info.wID;
            if (info.hSubMenu) {
                if (depth >= kMaxDepth) continue;
                // Send to and Open with fill their submenu when it is about to open.
                if (menu3) {
                    LRESULT ignored = 0;
                    menu3->HandleMenuMsg2(WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(info.hSubMenu), MAKELPARAM(i, 0), &ignored);
                } else if (menu2) {
                    menu2->HandleMenuMsg(WM_INITMENUPOPUP, reinterpret_cast<WPARAM>(info.hSubMenu), MAKELPARAM(i, 0));
                }
                Read(info.hSubMenu, item.children, depth + 1);
                Tidy(item.children);
                if (item.children.empty()) continue;
            } else if (info.wID >= kFirstCommand && info.wID <= kLastCommand) {
                wchar_t name[128] = {};
                if (SUCCEEDED(menu->GetCommandString(info.wID - kFirstCommand, GCS_VERBW, nullptr, reinterpret_cast<char*>(name), 128))) {
                    item.verb = Lower(name);
                }
            }
            if (item.label.empty()) continue; // drawn by the shell itself, which we do not host
            out.push_back(std::move(item));
        }
    }
};

ShellMenu::ShellMenu() : impl_(std::make_unique<Impl>()) {}
ShellMenu::~ShellMenu() = default;

std::shared_ptr<ShellMenu> ShellMenu::Open(HWND owner, const std::wstring& folder, const std::vector<std::wstring>& paths, bool extended) {
    ComPtr<IContextMenu> menu;
    if (paths.empty()) {
        Pidls id;
        PIDLIST_ABSOLUTE absolute = nullptr;
        if (FAILED(SHParseDisplayName(folder.c_str(), nullptr, &absolute, 0, nullptr)) || !absolute) return nullptr;
        id.absolute.push_back(absolute);
        ComPtr<IShellFolder> shellFolder;
        if (FAILED(SHBindToObject(nullptr, absolute, nullptr, IID_PPV_ARGS(shellFolder.GetAddressOf()))) ||
            FAILED(shellFolder->CreateViewObject(owner, IID_PPV_ARGS(menu.GetAddressOf()))) || !menu) {
            return nullptr;
        }
    } else {
        Pidls ids;
        for (const std::wstring& p : paths) {
            PIDLIST_ABSOLUTE id = nullptr;
            if (SUCCEEDED(SHParseDisplayName(p.c_str(), nullptr, &id, 0, nullptr)) && id) ids.absolute.push_back(id);
        }
        if (ids.absolute.empty()) return nullptr;
        // The items all live in one folder: bind to the first one's parent and take each item's last id.
        ComPtr<IShellFolder> parent;
        if (FAILED(SHBindToParent(ids.absolute.front(), IID_PPV_ARGS(parent.GetAddressOf()), nullptr))) return nullptr;
        std::vector<PCUITEMID_CHILD> children;
        for (PIDLIST_ABSOLUTE id : ids.absolute) children.push_back(ILFindLastID(id));
        if (FAILED(parent->GetUIObjectOf(owner, static_cast<UINT>(children.size()), children.data(), IID_IContextMenu, nullptr,
                                         reinterpret_cast<void**>(menu.GetAddressOf()))) ||
            !menu) {
            return nullptr;
        }
    }

    std::shared_ptr<ShellMenu> result(new ShellMenu);
    Impl& impl = *result->impl_;
    impl.owner = owner;
    impl.menu = menu;
    impl.popup = CreatePopupMenu();
    if (!impl.popup) return nullptr;
    const UINT flags = CMF_NORMAL | (paths.empty() ? 0 : CMF_CANRENAME) | (extended ? CMF_EXTENDEDVERBS : 0);
    if (FAILED(menu->QueryContextMenu(impl.popup, 0, kFirstCommand, kLastCommand, flags))) return nullptr;
    menu.As(&impl.menu2);
    menu.As(&impl.menu3);
    impl.Read(impl.popup, impl.items, 0);
    Tidy(impl.items);
    return result;
}

const std::vector<ShellMenuItem>& ShellMenu::Items() const { return impl_->items; }

void ShellMenu::Invoke(unsigned id, long x, long y) {
    if (id < kFirstCommand) return;
    const UINT index = id - kFirstCommand;
    CMINVOKECOMMANDINFOEX invoke{};
    invoke.cbSize = sizeof(invoke);
    invoke.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE | (GetKeyState(VK_CONTROL) < 0 ? CMIC_MASK_CONTROL_DOWN : 0) |
                   (GetKeyState(VK_SHIFT) < 0 ? CMIC_MASK_SHIFT_DOWN : 0);
    invoke.hwnd = impl_->owner;
    invoke.lpVerb = MAKEINTRESOURCEA(index);
    invoke.lpVerbW = MAKEINTRESOURCEW(index);
    invoke.nShow = SW_SHOWNORMAL;
    invoke.ptInvoke = {x, y};
    impl_->menu->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO*>(&invoke));
}

} // namespace bruma::platform

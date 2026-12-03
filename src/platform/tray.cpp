#include "platform/tray.h"

#include <shellapi.h>

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "core/i18n.h"
#include "core/log.h"

namespace bruma::platform {

using core::i18n::Tr;

namespace {

// The layout of NOTIFYICONDATA inside a WM_COPYDATA, which is always the 32-bit
// one: Explorer and apps of both bitnesses talk to each other through it.
#pragma pack(push, 4)
struct NotifyIconData32 {
    DWORD cbSize;
    DWORD hWnd;
    UINT uID;
    UINT uFlags;
    UINT uCallbackMessage;
    DWORD hIcon;
    WCHAR szTip[128];
    DWORD dwState;
    DWORD dwStateMask;
    WCHAR szInfo[256];
    UINT uVersion;
    WCHAR szInfoTitle[64];
    DWORD dwInfoFlags;
    GUID guidItem;
    DWORD hBalloonIcon;
};
struct ShellTrayData {
    DWORD signature;
    DWORD message;
    NotifyIconData32 nid;
};
#pragma pack(pop)

constexpr DWORD kTrayCopyData = 1;
constexpr DWORD kHeader = 8; // signature + message, before the NOTIFYICONDATA
constexpr DWORD kMinimum = kHeader + offsetof(NotifyIconData32, szTip);
constexpr DWORD kForwardTimeoutMs = 300;

UINT TaskbarCreated() {
    static const UINT message = RegisterWindowMessageW(L"TaskbarCreated");
    return message;
}

// Tells every app a taskbar exists, so each sends its icons again. A broadcast only
// reaches top-level windows; apps that listen on a message-only window (some of
// Windows Security's and the graphics drivers' tray helpers do) are told one by one.
void AnnounceTaskbar() {
    SendNotifyMessageW(HWND_BROADCAST, TaskbarCreated(), 0, 0);
    HWND hidden = nullptr;
    while ((hidden = FindWindowExW(HWND_MESSAGE, hidden, nullptr, nullptr)) != nullptr) {
        SendNotifyMessageW(hidden, TaskbarCreated(), 0, 0);
    }
}

HWND ExplorerTray(HWND ours) {
    HWND found = nullptr;
    while ((found = FindWindowExW(nullptr, found, L"Shell_TrayWnd", nullptr)) != nullptr) {
        if (found != ours) return found;
    }
    return nullptr;
}

core::TrayId IdOf(const NotifyIconData32& data) {
    core::TrayId id;
    id.window = static_cast<core::TrayHandle>(data.hWnd);
    id.id = data.uID;
    if (data.uFlags & NIF_GUID) std::memcpy(id.guid.data(), &data.guidItem, id.guid.size());
    return id;
}

bool MessageOf(DWORD message, core::TrayMessage& out) {
    switch (message) {
    case NIM_ADD: out = core::TrayMessage::Add; return true;
    case NIM_MODIFY: out = core::TrayMessage::Modify; return true;
    case NIM_DELETE: out = core::TrayMessage::Delete; return true;
    case NIM_SETVERSION: out = core::TrayMessage::SetVersion; return true;
    default: return false;
    }
}

} // namespace

bool Tray::Start(HINSTANCE instance, std::function<void()> changed) {
    changed_ = std::move(changed);

    WNDCLASSW tray{};
    tray.lpfnWndProc = Proc;
    tray.hInstance = instance;
    tray.lpszClassName = L"Shell_TrayWnd";
    RegisterClassW(&tray);
    tray.lpszClassName = L"TrayNotifyWnd";
    RegisterClassW(&tray);

    // Apps measure against this window to place their balloons, so it takes
    // Explorer's size; it is never shown.
    RECT bounds{0, 0, 1, 1};
    if (HWND explorer = ExplorerTray(nullptr)) GetWindowRect(explorer, &bounds);
    window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"Shell_TrayWnd", L"", WS_POPUP,
                              bounds.left, bounds.top, bounds.right - bounds.left,
                              bounds.bottom - bounds.top, nullptr, nullptr, instance, this);
    if (!window_) {
        core::Log(L"tray: could not create Shell_TrayWnd");
        return false;
    }
    // Some apps look for this child to find where the notification area is.
    notifyChild_ = CreateWindowExW(0, L"TrayNotifyWnd", nullptr, WS_CHILD, 0, 0, 1, 1, window_,
                                   nullptr, instance, nullptr);

    // Apps that started before Bruma only learn about the new tray from this.
    AnnounceTaskbar();
    core::Log(L"tray: Shell_TrayWnd created");
    return true;
}

void Tray::Stop(bool announce) {
    if (!window_) return;
    DestroyWindow(window_);
    window_ = nullptr;
    notifyChild_ = nullptr;
    Release(registry_.Prune([](core::TrayHandle) { return false; }));
    if (announce) AnnounceTaskbar();
}

void Tray::Release(const std::vector<core::TrayHandle>& icons) const {
    for (const core::TrayHandle icon : icons) DestroyIcon(reinterpret_cast<HICON>(icon));
}

void Tray::Keepalive() {
    if (!window_) return;
    // Apps take the first Shell_TrayWnd FindWindow gives them: topmost first.
    if (FindWindowW(L"Shell_TrayWnd", nullptr) != window_) {
        SetWindowPos(window_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    // An app that crashed never says NIM_DELETE.
    const auto gone = registry_.Prune([](core::TrayHandle window) {
        return IsWindow(reinterpret_cast<HWND>(window)) != FALSE;
    });
    if (!gone.empty()) {
        Release(gone);
        ++revision_;
        if (changed_) changed_();
    }
}

LRESULT Tray::Forward(UINT message, WPARAM wParam, LPARAM lParam) const {
    const HWND explorer = ExplorerTray(window_);
    if (!explorer) return 0;
    // Bounded: a busy or starting Explorer must not hold the whole bar.
    DWORD_PTR result = 0;
    if (!SendMessageTimeoutW(explorer, message, wParam, lParam, SMTO_ABORTIFHUNG | SMTO_NORMAL,
                             kForwardTimeoutMs, &result)) {
        return 0;
    }
    return static_cast<LRESULT>(result);
}

LRESULT Tray::OnCopyData(HWND, WPARAM wParam, LPARAM lParam) {
    const auto* copy = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
    if (!copy || copy->dwData != kTrayCopyData || !copy->lpData || copy->cbData < kMinimum) {
        return Forward(WM_COPYDATA, wParam, lParam);
    }

    const auto* data = static_cast<const ShellTrayData*>(copy->lpData);
    NotifyIconData32 nid{};
    std::memcpy(&nid, &data->nid, std::min<size_t>(sizeof(nid), copy->cbData - kHeader));

    bool ours = false;
    core::TrayMessage message{};
    if (MessageOf(data->message, message)) {
        core::TrayUpdate update;
        update.id = IdOf(nid);
        update.hasCallback = (nid.uFlags & NIF_MESSAGE) != 0;
        update.callback = nid.uCallbackMessage;
        update.hasIcon = (nid.uFlags & NIF_ICON) != 0;
        const bool copiesIcon =
            message == core::TrayMessage::Add || message == core::TrayMessage::Modify;
        if (copiesIcon && update.hasIcon && nid.hIcon) {
            // Our own copy: the app may destroy its handle whenever it likes.
            update.icon = reinterpret_cast<core::TrayHandle>(
                CopyIcon(reinterpret_cast<HICON>(static_cast<ULONG_PTR>(nid.hIcon))));
        }
        update.hasTip = (nid.uFlags & NIF_TIP) != 0;
        nid.szTip[127] = L'\0';
        update.tip = nid.szTip;
        update.hasHidden = (nid.uFlags & NIF_STATE) && (nid.dwStateMask & NIS_HIDDEN);
        update.hidden = (nid.dwState & NIS_HIDDEN) != 0;
        update.version = nid.uVersion;

        const core::TrayRegistry::Result result = registry_.Notify(message, update);
        ours = result.ok;
        Release(result.release);
        if (message == core::TrayMessage::Add && result.ok && result.changed) {
            wchar_t windowClass[64] = L"";
            GetClassNameW(reinterpret_cast<HWND>(update.id.window), windowClass, 64);
            core::Log(L"tray: + %ls id %u guid %02X%02X hidden %d tip \"%ls\"", windowClass,
                      update.id.id, update.id.guid[0], update.id.guid[1], update.hidden ? 1 : 0,
                      update.tip.c_str());
        }
        // The registry refused the message (an icon it never had), so it kept no copy.
        if (update.icon && !result.ok) DestroyIcon(reinterpret_cast<HICON>(update.icon));
        if (result.changed) {
            ++revision_;
            if (changed_) changed_();
        }
    }

    // Explorer's own taskbar keeps its list too.
    const LRESULT theirs = Forward(WM_COPYDATA, wParam, lParam);
    return ours || theirs;
}

LRESULT CALLBACK Tray::Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* self = reinterpret_cast<Tray*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);

    if (message == WM_COPYDATA && lParam) return self->OnCopyData(hwnd, wParam, lParam);
    if (message == WM_WINDOWPOSCHANGED &&
        (reinterpret_cast<const WINDOWPOS*>(lParam)->flags & SWP_SHOWWINDOW)) {
        ShowWindow(hwnd, SW_HIDE);
    }
    // The rest of what Explorer's tray understands goes to Explorer. Registered
    // messages (0xC000 and up) such as TaskbarCreated are not part of it.
    if ((message >= WM_USER && message < 0xC000) || message == WM_COMMAND ||
        message == WM_ACTIVATEAPP) {
        return self->Forward(message, wParam, lParam);
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

std::wstring Tray::Name(const core::TrayIcon& icon) const {
    std::wstring program;
    DWORD pid = 0;
    GetWindowThreadProcessId(reinterpret_cast<HWND>(icon.id.window), &pid);
    if (pid) {
        if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t path[MAX_PATH]{};
            DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(process, 0, path, &size)) {
                program = path;
                program = program.substr(program.find_last_of(L'\\') + 1);
                if (program.size() > 4 &&
                    _wcsicmp(program.c_str() + program.size() - 4, L".exe") == 0) {
                    program.resize(program.size() - 4);
                }
            }
            CloseHandle(process);
        }
    }
    const std::wstring name = core::TrayStableName(icon.tip, program);
    return name.empty() ? std::wstring(Tr(L"App")) : name;
}

std::string Tray::StableName(const core::TrayIcon& icon) const {
    const std::wstring name = Name(icon);
    const int size = WideCharToMultiByte(CP_UTF8, 0, name.c_str(), static_cast<int>(name.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, name.c_str(), static_cast<int>(name.size()), utf8.data(), size,
                        nullptr, nullptr);
    return utf8;
}

void Tray::Click(const core::TrayId& id, UINT button, POINT screen) {
    const core::TrayIcon* found = registry_.Find(id);
    if (!found) return;
    const core::TrayIcon icon = *found;
    const HWND app = reinterpret_cast<HWND>(icon.id.window);
    if (!IsWindow(app)) return;

    DWORD pid = 0;
    GetWindowThreadProcessId(app, &pid);
    AllowSetForegroundWindow(pid);

    const bool left = button == WM_LBUTTONUP;
    // NOTIFYICON_VERSION_4 packs the position and the icon's id differently.
    const auto send = [&](UINT event) {
        const WPARAM w = icon.version >= 4 ? MAKEWPARAM(screen.x, screen.y) : icon.id.id;
        const LPARAM l = icon.version >= 4 ? MAKELPARAM(event, icon.id.id) : event;
        SendNotifyMessageW(app, icon.callback, w, l);
    };
    send(left ? WM_LBUTTONDOWN : WM_RBUTTONDOWN);
    send(button);
    if (icon.version >= 3) send(left ? NIN_SELECT : WM_CONTEXTMENU);
}

} // namespace bruma::platform

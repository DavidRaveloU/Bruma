#include "platform/windows_taskbar.h"

#include <windows.h>

#include <shellapi.h>

#include <cstdio>
#include <string>
#include <vector>

#include "core/log.h"
#include "core/paths.h"
#include "core/taskbar_state.h"
#include "platform/guard_launch.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kAdvancedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";
constexpr wchar_t kMonitors[] = L"MMTaskbarEnabled";
constexpr wchar_t kRunOnceKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
constexpr wchar_t kRunOnceName[] = L"BrumaTaskbarRepair";
constexpr DWORD kTellExplorerMs = 500;

std::wstring StatePath() { return core::Join(core::Join(core::LocalAppData(), L"Bruma"), L"taskbar-state.txt"); }

core::TaskbarState LoadState() {
    FILE* file = nullptr;
    std::string text;
    if (_wfopen_s(&file, StatePath().c_str(), L"rb") == 0 && file) {
        char buffer[256];
        size_t read = 0;
        while ((read = fread(buffer, 1, sizeof(buffer), file)) > 0 && text.size() < 4096) text.append(buffer, read);
        fclose(file);
    }
    return core::ParseTaskbarState(text);
}

bool SaveState(const core::TaskbarState& state) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, StatePath().c_str(), L"wb") != 0 || !file) return false;
    const std::string text = core::FormatTaskbarState(state);
    const bool written = fwrite(text.data(), 1, text.size(), file) == text.size();
    return fclose(file) == 0 && written;
}

// A killed Bruma cannot put the taskbar back; the next sign-in runs `Bruma.exe --repair-banners`.
void RegisterRepair() {
    StartGuard();
    wchar_t exe[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
    const std::wstring command = std::wstring(L"\"") + exe + L"\" --repair-banners";
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunOnceKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        return;
    }
    RegSetValueExW(key, kRunOnceName, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                   static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

void UnregisterRepair() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunOnceKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    RegDeleteValueW(key, kRunOnceName);
    RegCloseKey(key);
}

bool IsExplorerTaskbar(HWND window) {
    wchar_t name[64] = {};
    if (!GetClassNameW(window, name, 64) || !core::IsExplorerTaskbarClass(name)) return false;
    // Bruma's own Shell_TrayWnd (the tray registry's, never shown) is not Explorer's.
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    return pid != GetCurrentProcessId();
}

// Hiding is a synchronous ShowWindow: ShowWindowAsync and an asynchronous SetWindowPos both
// answer once and are then ignored while Explorer is still handling its own show. A synchronous
// call waits for Explorer, so it only ever runs on a thread of its own, never the UI thread.
BOOL CALLBACK HideOne(HWND window, LPARAM) {
    if (IsExplorerTaskbar(window) && IsWindowVisible(window)) ShowWindow(window, SW_HIDE);
    return TRUE;
}

BOOL CALLBACK ShowOne(HWND window, LPARAM) {
    if (IsExplorerTaskbar(window) && !IsWindowVisible(window)) ShowWindow(window, SW_SHOWNOACTIVATE);
    return TRUE;
}

DWORD WINAPI ShowAllThread(LPVOID) {
    EnumWindows(ShowOne, 0);
    return 0;
}

// Runs `function` on its own thread and waits at most `ms` for it: a hung Explorer must not
// keep Bruma, or the guard, from ending.
bool RunBounded(LPTHREAD_START_ROUTINE function, DWORD ms) {
    HANDLE thread = CreateThread(nullptr, 0, function, nullptr, 0, nullptr);
    if (!thread) return false;
    const bool done = WaitForSingleObject(thread, ms) == WAIT_OBJECT_0;
    CloseHandle(thread);
    return done;
}

BOOL CALLBACK TellOne(HWND window, LPARAM) {
    wchar_t name[64] = {};
    if (GetClassNameW(window, name, 64) && wcscmp(name, L"Shell_TrayWnd") == 0 && IsExplorerTaskbar(window)) {
        DWORD_PTR ignored = 0;
        SendMessageTimeoutW(window, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"TraySettings"),
                            SMTO_ABORTIFHUNG, kTellExplorerMs, &ignored);
    }
    return TRUE;
}

UINT_PTR AppBarState(bool set, UINT_PTR state) {
    APPBARDATA data{sizeof(data)};
    data.lParam = static_cast<LPARAM>(state);
    return SHAppBarMessage(set ? ABM_SETSTATE : ABM_GETSTATE, &data);
}

// The value of MMTaskbarEnabled: kAbsent when it does not exist.
int ReadMonitors() {
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, kAdvancedKey, kMonitors, RRF_RT_REG_DWORD, nullptr, &value, &size) !=
        ERROR_SUCCESS) {
        return core::TaskbarState::kAbsent;
    }
    return static_cast<int>(value);
}

void WriteMonitors(int value) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kAdvancedKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (value == core::TaskbarState::kAbsent) {
        RegDeleteValueW(key, kMonitors);
    } else {
        const DWORD data = static_cast<DWORD>(value);
        RegSetValueExW(key, kMonitors, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&data), sizeof(data));
    }
    RegCloseKey(key);
}

// Explorer re-reads the taskbar settings when told, as the Settings app does.
void TellExplorer() { EnumWindows(TellOne, 0); }

// shortcut: a taskbar docked at the top is not reclaimed (Bruma's own bar is there); do it when
// someone asks for the Windows taskbar at the top.
void ReclaimEdges() {
    std::vector<RECT> bars;
    EnumWindows(
        [](HWND window, LPARAM list) -> BOOL {
            RECT rect{};
            if (IsExplorerTaskbar(window) && GetWindowRect(window, &rect)) {
                reinterpret_cast<std::vector<RECT>*>(list)->push_back(rect);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&bars));

    struct Context {
        const std::vector<RECT>* bars;
        bool changed;
    } context{&bars, false};
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
            auto* context = reinterpret_cast<Context*>(data);
            MONITORINFO info{sizeof(info)};
            if (!GetMonitorInfoW(monitor, &info)) return TRUE;
            RECT want = info.rcWork;
            for (const RECT& bar : *context->bars) {
                if (MonitorFromRect(&bar, MONITOR_DEFAULTTONEAREST) != monitor) continue;
                const bool wide = bar.right - bar.left >= bar.bottom - bar.top;
                const LONG midX = (info.rcMonitor.left + info.rcMonitor.right) / 2;
                const LONG midY = (info.rcMonitor.top + info.rcMonitor.bottom) / 2;
                if (wide && bar.top >= midY && want.bottom == bar.top) {
                    want.bottom = info.rcMonitor.bottom;
                } else if (!wide && bar.left >= midX && want.right == bar.left) {
                    want.right = info.rcMonitor.right;
                } else if (!wide && bar.right <= midX && want.left == bar.right) {
                    want.left = info.rcMonitor.left;
                }
            }
            if (!EqualRect(&want, &info.rcWork)) {
                // No SPIF_SENDCHANGE: the broadcast makes Explorer recompute and undo it.
                SystemParametersInfoW(SPI_SETWORKAREA, 0, &want, 0);
                context->changed = true;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&context));
    if (!context.changed) return;

    // Maximised windows refit to the new work area when told; only theirs, never the broadcast.
    EnumWindows(
        [](HWND window, LPARAM) -> BOOL {
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            wchar_t name[64] = {};
            GetClassNameW(window, name, 64);
            if (pid == GetCurrentProcessId() || core::IsExplorerTaskbarClass(name) || !IsWindowVisible(window) ||
                !IsZoomed(window)) {
                return TRUE;
            }
            DWORD_PTR ignored = 0;
            SendMessageTimeoutW(window, WM_SETTINGCHANGE, SPI_SETWORKAREA, 0, SMTO_ABORTIFHUNG, 200, &ignored);
            return TRUE;
        },
        0);
}

// Windows shows a taskbar window (the Win key, a notification, Explorer restarting) and the hook
// wakes the keeper, which hides it. One hide is not enough: Explorer is still finishing its show
// when the event arrives and may show the window again, so each wake-up is followed by a few
// quick re-checks, and a slow pass catches whatever raises no event at all.
constexpr DWORD kRetryMs = 120;
constexpr int kRetries = 8;
constexpr DWORD kSafetyMs = 1000;
HANDLE gWake = nullptr;
HANDLE gStop = nullptr;
HANDLE gKeeper = nullptr;

struct KeeperHandles {
    HANDLE stop;
    HANDLE wake;
};

// Takes its own copy of the handles: Shutdown closes the globals even when this thread is stuck in a
// hung Explorer and has not seen the stop yet.
DWORD WINAPI Keep(LPVOID argument) {
    const KeeperHandles handles = *static_cast<KeeperHandles*>(argument);
    delete static_cast<KeeperHandles*>(argument);
    const HANDLE waits[2] = {handles.stop, handles.wake};
    int burst = 0;
    for (;;) {
        const DWORD woken = WaitForMultipleObjects(2, waits, FALSE, burst > 0 ? kRetryMs : kSafetyMs);
        if (woken == WAIT_OBJECT_0 || woken == WAIT_FAILED) return 0;
        if (woken == WAIT_OBJECT_0 + 1) {
            burst = kRetries;
        } else if (burst > 0) {
            --burst;
        }
        EnumWindows(HideOne, 0);
    }
}

// Out of context: runs on the thread that pumps messages, so it only wakes the keeper.
void CALLBACK OnWindowEvent(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (!window || object != OBJID_WINDOW || child != CHILDID_SELF) return;
    if (IsExplorerTaskbar(window) && IsWindowVisible(window)) SetEvent(gWake);
}

} // namespace

struct WindowsTaskbar::Impl {
    HWINEVENTHOOK hook = nullptr;
    bool active = false;

    // Puts back what the state file says Bruma changed, then shows the taskbar.
    void Restore() {
        const core::TaskbarState state = LoadState();
        if (state.monitors != core::TaskbarState::kUntouched) {
            WriteMonitors(state.monitors);
        }
        if (state.autohide != core::TaskbarState::kUntouched) {
            AppBarState(true, static_cast<UINT_PTR>(state.autohide));
        }
        RunBounded(ShowAllThread, 2000);
        if (state.Changed()) TellExplorer();
        DeleteFileW(StatePath().c_str());
        UnregisterRepair();
    }
};

WindowsTaskbar::WindowsTaskbar() : impl_(std::make_unique<Impl>()) {}

WindowsTaskbar::~WindowsTaskbar() { Shutdown(); }

bool WindowsTaskbar::Init() {
    if (impl_->active) return true;
    core::EnsureDirectory(core::Join(core::LocalAppData(), L"Bruma"));

    // A past run that was killed left its state behind: those values are the user's, not what is
    // set now, so they are kept.
    core::TaskbarState state = LoadState();
    const UINT_PTR autohide = AppBarState(false, 0);
    const int monitors = ReadMonitors();
    bool turnAutohideOff = (autohide & ABS_AUTOHIDE) != 0;
    bool turnMonitorsOff = monitors != 0;
    if (turnAutohideOff && state.autohide == core::TaskbarState::kUntouched) state.autohide = static_cast<int>(autohide);
    if (turnMonitorsOff && state.monitors == core::TaskbarState::kUntouched) state.monitors = monitors;

    // The state goes to disk before the settings change, so a crash in between leaves a
    // restore that puts back what already is, never a change nobody can undo.
    if (state.Changed()) {
        if (!SaveState(state)) {
            // Nothing could be put back later, so nothing is changed: the taskbar is only hidden.
            core::Log(L"windows taskbar: state file not written, autohide and monitors left alone");
            turnAutohideOff = turnMonitorsOff = false;
        } else {
            RegisterRepair();
        }
    }
    if (turnAutohideOff) AppBarState(true, autohide & ~static_cast<UINT_PTR>(ABS_AUTOHIDE));
    if (turnMonitorsOff) WriteMonitors(0);
    if (turnAutohideOff || turnMonitorsOff) TellExplorer();

    gWake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    gStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (gWake && gStop) gKeeper = CreateThread(nullptr, 0, Keep, new KeeperHandles{gStop, gWake}, 0, nullptr);
    if (gKeeper) SetEvent(gWake); // the first hide
    ReclaimEdges();
    impl_->hook = SetWinEventHook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW, nullptr, OnWindowEvent, 0, 0,
                                  WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (!impl_->hook) core::Log(L"windows taskbar: window hook failed");
    impl_->active = true;
    core::Log(L"windows taskbar: hidden (autohide %ls, monitors %d)", turnAutohideOff ? L"was on" : L"was off", monitors);
    return true;
}

void WindowsTaskbar::Shutdown() {
    if (!impl_->active) return;
    impl_->active = false;
    if (impl_->hook) UnhookWinEvent(impl_->hook);
    impl_->hook = nullptr;
    if (gKeeper) {
        SetEvent(gStop);
        // A keeper stuck in a hung Explorer is left behind; it ends on its own with the process.
        WaitForSingleObject(gKeeper, 2000);
        CloseHandle(gKeeper);
        gKeeper = nullptr;
    }
    if (gWake) CloseHandle(gWake);
    if (gStop) CloseHandle(gStop);
    gWake = gStop = nullptr;
    impl_->Restore();
    core::Log(L"windows taskbar: restored");
}

void WindowsTaskbar::ReclaimWorkArea() {
    if (impl_->active) ReclaimEdges();
}

void WindowsTaskbar::Repair() {
    impl_->Restore();
    core::Log(L"windows taskbar: repaired");
}

} // namespace bruma::platform

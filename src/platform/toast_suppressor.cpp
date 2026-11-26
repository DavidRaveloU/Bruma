#include "platform/toast_suppressor.h"

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/log.h"
#include "core/paths.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kSettingsKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Notifications\\Settings";
constexpr wchar_t kShowBanner[] = L"ShowBanner";
// The switch behind Settings > System > Notifications > "Allow notifications to
// play sounds". Global, which is what Do Not Disturb needs: one app left audible
// would defeat it. Measured to silence a toast on this setup.
constexpr wchar_t kGlobalSound[] = L"NOC_GLOBAL_SETTING_ALLOW_NOTIFICATION_SOUND";
// How the global sound switch is written in the state file; no app key has this name.
constexpr wchar_t kSoundEntry[] = L"#sound";
constexpr DWORD kPassMs = 2000;

// A killed or crashed Bruma cannot put the banners back, and if Bruma is not what
// starts next they stay off. While anything is changed, a RunOnce entry makes the
// next sign-in run `Bruma.exe --repair-banners`, which restores and exits. A clean
// restore deletes the entry; Windows deletes it itself once it has run.
constexpr wchar_t kRunOnceKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
constexpr wchar_t kRunOnceName[] = L"BrumaBannerRepair";

// BrumaGuard, next to the executable, waits for this process to end and repairs the
// banners at once if it was killed. Started once per run, the first time something is
// changed. Its parent is made the desktop shell rather than Bruma, so ending Bruma's
// task in Task Manager does not take it along; if that cannot be arranged it is
// started as an ordinary child, which still covers a crash.
void StartGuardOnce() {
    static bool started = false;
    if (started) return;
    started = true;

    wchar_t exe[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
    std::wstring guard = exe;
    const size_t slash = guard.find_last_of(L'\\');
    if (slash == std::wstring::npos) return;
    guard = guard.substr(0, slash + 1) + L"BrumaGuard.exe";
    if (GetFileAttributesW(guard.c_str()) == INVALID_FILE_ATTRIBUTES) {
        core::Log(L"toast suppressor: BrumaGuard.exe not found next to the executable");
        return;
    }

    std::wstring command = L"\"" + guard + L"\" " + std::to_wstring(GetCurrentProcessId());

    HANDLE parent = nullptr;
    DWORD shellPid = 0;
    if (HWND shell = GetShellWindow()) GetWindowThreadProcessId(shell, &shellPid);
    if (shellPid != 0) parent = OpenProcess(PROCESS_CREATE_PROCESS, FALSE, shellPid);

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    std::vector<BYTE> attributes;
    DWORD flags = CREATE_NO_WINDOW;
    if (parent) {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        attributes.resize(size);
        startup.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributes.data());
        if (InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &size) &&
            UpdateProcThreadAttribute(startup.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_PARENT_PROCESS,
                                      &parent, sizeof(parent), nullptr, nullptr)) {
            flags |= EXTENDED_STARTUPINFO_PRESENT;
        } else {
            startup.lpAttributeList = nullptr;
        }
    }

    PROCESS_INFORMATION info{};
    // Out of Bruma's job when it has one, so a job that is closed cannot take it.
    BOOL ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE,
                             flags | CREATE_BREAKAWAY_FROM_JOB, nullptr, nullptr,
                             &startup.StartupInfo, &info);
    if (!ok) {
        ok = CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, flags, nullptr, nullptr,
                            &startup.StartupInfo, &info);
    }
    if (startup.lpAttributeList) DeleteProcThreadAttributeList(startup.lpAttributeList);
    if (parent) CloseHandle(parent);
    if (!ok) {
        core::Log(L"toast suppressor: could not start BrumaGuard (%lu)", GetLastError());
        return;
    }
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
}

void RegisterRepair() {
    StartGuardOnce();
    wchar_t exe[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
    const std::wstring command = std::wstring(L"\"") + exe + L"\" --repair-banners";
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunOnceKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return;
    }
    RegSetValueExW(key, kRunOnceName, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                   static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

void UnregisterRepair() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunOnceKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return;
    }
    RegDeleteValueW(key, kRunOnceName);
    RegCloseKey(key);
}
constexpr int kAbsent = -1;

// A banner moved this far is out of every monitor, and recognisable afterwards.
constexpr int kParkedAt = -32000;

std::wstring StatePath() {
    return core::Join(core::Join(core::LocalAppData(), L"Bruma"), L"banner-state.txt");
}

// kAbsent when the value does not exist, which Windows reads as its default ("on").
int ReadDword(HKEY key, const wchar_t* name) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    DWORD type = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(&value), &size) !=
            ERROR_SUCCESS ||
        type != REG_DWORD) {
        return kAbsent;
    }
    return static_cast<int>(value);
}

int ReadShowBanner(HKEY key) { return ReadDword(key, kShowBanner); }

// Puts `name` back to what it was before we set it to 0: deleted if it did not
// exist, otherwise its old value. Does nothing if something else changed it since.
void RestoreDword(HKEY key, const wchar_t* name, int previous) {
    if (ReadDword(key, name) != 0) return;
    if (previous == kAbsent) {
        RegDeleteValueW(key, name);
        return;
    }
    const DWORD value = static_cast<DWORD>(previous);
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
}

// The banner Windows draws: a CoreWindow of ShellExperienceHost whose title says
// "notification". The Start menu and the quick settings flyout are CoreWindows
// of other hosts or have other titles, so they are left alone.
// shortcut: the title is localised, so only English, Spanish and Portuguese match;
// add a language when a banner slips through.
bool IsBanner(HWND window) {
    wchar_t className[64] = {};
    if (!GetClassNameW(window, className, 64) || wcscmp(className, L"Windows.UI.Core.CoreWindow")) {
        return false;
    }
    wchar_t title[128] = {};
    GetWindowTextW(window, title, 128);
    _wcslwr_s(title);
    if (!wcsstr(title, L"notification") && !wcsstr(title, L"notifica")) return false;

    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return false;
    wchar_t path[MAX_PATH] = {};
    DWORD length = MAX_PATH;
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
    CloseHandle(process);
    if (!ok) return false;
    _wcslwr_s(path);
    return wcsstr(path, L"shellexperiencehost.exe") != nullptr;
}

HWND gParked = nullptr;
RECT gParkedFrom{};

// Windows keeps one banner window and reuses it, so a toast can appear by that
// window being uncloaked or moved into view rather than shown anew.
constexpr DWORD kHookedEvents[] = {EVENT_OBJECT_SHOW, EVENT_OBJECT_LOCATIONCHANGE,
                                   0x8018 /* EVENT_OBJECT_UNCLOAKED */};
HWINEVENTHOOK gHooks[std::size(kHookedEvents)] = {};

void CALLBACK OnWindowShown(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
    if (object != OBJID_WINDOW || !window || !IsBanner(window)) return;
    RECT rect{};
    if (!GetWindowRect(window, &rect) || rect.left <= kParkedAt + 1000) return;
    gParked = window;
    gParkedFrom = rect;
    SetWindowPos(window, nullptr, kParkedAt, kParkedAt, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

} // namespace

struct ToastSuppressor::Impl {
    // app key -> the ShowBanner value it had before, or kAbsent.
    std::map<std::wstring, int> changed;
    // The global sound switch, when Do Not Disturb turned it off.
    bool soundOwned = false;
    int soundPrevious = kAbsent;

    // Guards `changed`, the sound fields and the state file against the worker and
    // the UI thread (MuteSound). Not held by Recover/RestoreAll, which only run
    // while the worker does not.
    std::mutex mutex;

    HANDLE stop = nullptr;
    std::thread worker;

    void Save() const {
        const std::wstring path = StatePath();
        FILE* file = nullptr;
        if (_wfopen_s(&file, path.c_str(), L"w, ccs=UTF-8") != 0 || !file) {
            core::Log(L"toast suppressor: cannot write the state file");
            return;
        }
        for (const auto& [name, previous] : changed) {
            fwprintf(file, L"%d\t%ls\n", previous, name.c_str());
        }
        if (soundOwned) fwprintf(file, L"%d\t%ls\n", soundPrevious, kSoundEntry);
        fclose(file);
        if (changed.empty() && !soundOwned) UnregisterRepair();
        else RegisterRepair();
    }

    // A previous run that never reached Shutdown left its list behind.
    void Recover() {
        FILE* file = nullptr;
        if (_wfopen_s(&file, StatePath().c_str(), L"r, ccs=UTF-8") != 0 || !file) return;
        wchar_t line[1024];
        while (fgetws(line, static_cast<int>(std::size(line)), file)) {
            std::wstring text = line;
            while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r')) text.pop_back();
            const size_t tab = text.find(L'\t');
            if (tab == std::wstring::npos) continue;
            const std::wstring name = text.substr(tab + 1);
            const int previous = _wtoi(text.substr(0, tab).c_str());
            if (name == kSoundEntry) {
                soundOwned = true;
                soundPrevious = previous;
            } else {
                changed[name] = previous;
            }
        }
        fclose(file);
        if (!changed.empty() || soundOwned) {
            core::Log(L"toast suppressor: repairing %zu app(s)%ls from a past run", changed.size(),
                      soundOwned ? L" and the sound switch" : L"");
        }
        RestoreAll();
    }

    void Pass() {
        std::lock_guard<std::mutex> lock(mutex);
        HKEY settings = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, KEY_READ, &settings) != ERROR_SUCCESS) {
            return;
        }
        bool dirty = false;
        wchar_t name[512];
        for (DWORD index = 0;; ++index) {
            DWORD length = static_cast<DWORD>(std::size(name));
            if (RegEnumKeyExW(settings, index, name, &length, nullptr, nullptr, nullptr, nullptr) !=
                ERROR_SUCCESS) {
                break;
            }
            if (changed.count(name)) continue;

            HKEY app = nullptr;
            if (RegOpenKeyExW(settings, name, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &app) !=
                ERROR_SUCCESS) {
                continue;
            }
            const int current = ReadShowBanner(app);
            // Already off: that is the user's choice, not ours to undo later.
            if (current != 0) {
                const DWORD off = 0;
                if (RegSetValueExW(app, kShowBanner, 0, REG_DWORD,
                                   reinterpret_cast<const BYTE*>(&off), sizeof(off)) == ERROR_SUCCESS) {
                    changed[name] = current;
                    dirty = true;
                }
            }
            RegCloseKey(app);
        }
        RegCloseKey(settings);
        // Written after the registry, so the list never promises a restore for a
        // change that did not happen; a crash between the two leaves one app off.
        if (dirty) Save();
    }

    void RestoreAll() {
        HKEY settings = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, KEY_READ, &settings) == ERROR_SUCCESS) {
            for (const auto& [name, previous] : changed) {
                HKEY app = nullptr;
                if (RegOpenKeyExW(settings, name.c_str(), 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &app) !=
                    ERROR_SUCCESS) {
                    continue;
                }
                // Anything but 0 means the user turned banners back on meanwhile.
                RestoreDword(app, kShowBanner, previous);
                RegCloseKey(app);
            }
            RegCloseKey(settings);
        }
        changed.clear();
        RestoreSound();
        DeleteFileW(StatePath().c_str());
        UnregisterRepair();
    }

    void RestoreSound() {
        if (!soundOwned) return;
        HKEY settings = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                          &settings) == ERROR_SUCCESS) {
            RestoreDword(settings, kGlobalSound, soundPrevious);
            RegCloseKey(settings);
        }
        soundOwned = false;
    }

    void MuteSound(bool mute) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!mute) {
            if (!soundOwned) return;
            RestoreSound();
            Save();
            return;
        }
        if (soundOwned) return;

        HKEY settings = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kSettingsKey, 0, KEY_QUERY_VALUE | KEY_SET_VALUE,
                          &settings) != ERROR_SUCCESS) {
            return;
        }
        const int current = ReadDword(settings, kGlobalSound);
        // Already off: the user's own choice, not ours to switch back on later.
        if (current != 0) {
            const DWORD off = 0;
            if (RegSetValueExW(settings, kGlobalSound, 0, REG_DWORD,
                               reinterpret_cast<const BYTE*>(&off), sizeof(off)) == ERROR_SUCCESS) {
                soundOwned = true;
                soundPrevious = current;
                Save();
            }
        }
        RegCloseKey(settings);
    }

    void Run() {
        do {
            Pass();
        } while (WaitForSingleObject(stop, kPassMs) == WAIT_TIMEOUT);
    }
};

ToastSuppressor::ToastSuppressor() : impl_(std::make_unique<Impl>()) {}

ToastSuppressor::~ToastSuppressor() { Shutdown(); }

bool ToastSuppressor::Init() {
    if (impl_->worker.joinable()) return true;
    core::EnsureDirectory(core::Join(core::LocalAppData(), L"Bruma"));
    impl_->Recover();

    impl_->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!impl_->stop) return false;
    impl_->worker = std::thread([this] { impl_->Run(); });

    // Skip our own process: the hook only matters for banners other apps cause.
    for (size_t i = 0; i < std::size(kHookedEvents); ++i) {
        gHooks[i] = SetWinEventHook(kHookedEvents[i], kHookedEvents[i], nullptr, OnWindowShown, 0,
                                    0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (!gHooks[i]) core::Log(L"toast suppressor: window hook 0x%lX failed", kHookedEvents[i]);
    }
    return true;
}

void ToastSuppressor::Repair() {
    core::EnsureDirectory(core::Join(core::LocalAppData(), L"Bruma"));
    impl_->Recover();
}

void ToastSuppressor::MuteSound(bool mute) { impl_->MuteSound(mute); }

void ToastSuppressor::Shutdown() {
    for (HWINEVENTHOOK& hook : gHooks) {
        if (hook) UnhookWinEvent(hook);
        hook = nullptr;
    }
    // Windows reuses its banner window; leave it where it belongs.
    if (gParked && IsWindow(gParked)) {
        SetWindowPos(gParked, nullptr, gParkedFrom.left, gParkedFrom.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    gParked = nullptr;

    if (!impl_->worker.joinable()) return;
    SetEvent(impl_->stop);
    impl_->worker.join();
    CloseHandle(impl_->stop);
    impl_->stop = nullptr;
    impl_->RestoreAll();
}

} // namespace bruma::platform

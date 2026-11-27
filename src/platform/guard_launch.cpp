#include "platform/guard_launch.h"

#include <windows.h>

#include <string>
#include <vector>

#include "core/log.h"

namespace bruma::platform {

// BrumaGuard, next to the executable, waits for this process to end and repairs the
// banners at once if it was killed. Started once per run, the first time something is
// changed. Its parent is made the desktop shell rather than Bruma, so ending Bruma's
// task in Task Manager does not take it along; if that cannot be arranged it is
// started as an ordinary child, which still covers a crash.
void StartGuard() {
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

} // namespace bruma::platform

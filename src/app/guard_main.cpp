// BrumaGuard: waits for a Bruma process to end. If it left Windows' notification banners
// switched off or the Windows taskbar hidden (killed from Task Manager, crashed) it puts them back at once, and if Bruma
// crashed it starts it again. A clean exit has already restored everything and is the user's
// choice, as is "End task": neither is restarted. Bruma starts the guard at launch, and the new
// Bruma starts the next one.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "core/guard_policy.h"
#include "core/log.h"
#include "core/paths.h"
#include "platform/toast_suppressor.h"
#include "platform/windows_taskbar.h"

namespace {

long long NowMs() {
    FILETIME time;
    GetSystemTimeAsFileTime(&time);
    ULARGE_INTEGER value{};
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return static_cast<long long>(value.QuadPart / 10000);
}

std::wstring CrashLogPath() {
    const std::wstring dir = bruma::core::Join(bruma::core::LocalAppData(), L"Bruma");
    return bruma::core::Join(dir, L"crashes.txt");
}

std::vector<long long> ReadCrashes(const std::wstring& path) {
    std::vector<long long> out;
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"r") == 0 && file) {
        long long at = 0;
        while (fscanf_s(file, "%lld", &at) == 1) out.push_back(at);
        fclose(file);
    }
    return out;
}

// Keeps only the crashes still inside the window, plus this one.
void WriteCrashes(const std::wstring& path, const std::vector<long long>& earlier, long long now) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w") == 0 && file) {
        for (const long long at : earlier) {
            if (now - at < bruma::core::kCrashWindowMs) fprintf(file, "%lld\n", at);
        }
        fprintf(file, "%lld\n", now);
        fclose(file);
    }
}

void StartBruma() {
    wchar_t exe[MAX_PATH] = {};
    if (!GetModuleFileNameW(nullptr, exe, MAX_PATH)) return;
    std::wstring bruma = exe;
    const size_t slash = bruma.find_last_of(L'\\');
    if (slash == std::wstring::npos) return;
    bruma = bruma.substr(0, slash + 1) + L"Bruma.exe";
    std::wstring command = L"\"" + bruma + L"\"";

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &info)) {
        bruma::core::Log(L"guard: could not restart Bruma (%lu)", GetLastError());
        return;
    }
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR commandLine, int) {
    using namespace bruma;

    const DWORD pid = commandLine ? static_cast<DWORD>(_wtoi(commandLine)) : 0;
    if (pid == 0) return 1;

    // A process that is already gone cannot be opened, which is as good as ended.
    DWORD exitCode = 0;
    if (HANDLE watched = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        WaitForSingleObject(watched, INFINITE);
        GetExitCodeProcess(watched, &exitCode);
        CloseHandle(watched);
    }

    // A new Bruma may already be running; the banners are its now, not ours to undo.
    HANDLE singleton = CreateMutexW(nullptr, TRUE, L"Local\\Bruma.Bar.Singleton");
    const bool taken = singleton && GetLastError() == ERROR_ALREADY_EXISTS;
    if (singleton) CloseHandle(singleton);
    if (taken) return 0;

    platform::ToastSuppressor suppressor;
    suppressor.Repair();
    platform::WindowsTaskbar taskbar;
    taskbar.Repair();
    core::Log(L"guard: bruma ended (exit code 0x%08lX), banners and taskbar repaired", exitCode);

    if (core::IsCrashExit(exitCode)) {
        const std::wstring path = CrashLogPath();
        const std::vector<long long> earlier = ReadCrashes(path);
        const long long now = NowMs();
        WriteCrashes(path, earlier, now);
        if (core::AllowRestart(earlier, now)) {
            core::Log(L"guard: restarting Bruma after a crash");
            StartBruma();
        } else {
            core::Log(L"guard: Bruma crashed too often, not restarting");
        }
    }
    return 0;
}

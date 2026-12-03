#include "platform/report.h"

#include <windows.h>

#include <dbghelp.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "bruma_version.h"
#include "core/log.h"
#include "core/paths.h"

namespace bruma::platform {
namespace {

constexpr size_t kKeptDumps = 3;
wchar_t gDumpDir[MAX_PATH] = L"";

std::wstring BaseDir() { return core::Join(core::LocalAppData(), L"Bruma"); }
std::wstring Widen(const char* ascii) { return std::wstring(ascii, ascii + strlen(ascii)); }

LONG WINAPI OnCrash(EXCEPTION_POINTERS* info) {
    static LONG once = 0;
    if (InterlockedExchange(&once, 1) != 0 || !gDumpDir[0]) return EXCEPTION_CONTINUE_SEARCH;
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t path[MAX_PATH];
    swprintf_s(path, L"%ls\\bruma-%04d%02d%02d-%02d%02d%02d.dmp", gDumpDir, now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION exception{GetCurrentThreadId(), info, FALSE};
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                          static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithThreadInfo), &exception, nullptr, nullptr);
        CloseHandle(file);
    }
    return EXCEPTION_CONTINUE_SEARCH; // let Windows end the process as it always did
}

// Runs a program without a console window; returns its exit code, or -1 when it did not run.
int Run(std::wstring command) {
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        return -1;
    }
    DWORD code = static_cast<DWORD>(-1);
    if (WaitForSingleObject(process.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

void WriteText(const std::wstring& path, const std::string& text) {
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") == 0 && file) {
        fwrite(text.data(), 1, text.size(), file);
        fclose(file);
    }
}

std::string WindowsBuild() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW info{};
    info.dwOSVersionInfoSize = sizeof(info);
    const auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    if (!fn || fn(&info) != 0) return "unknown";
    return std::to_string(info.dwMajorVersion) + "." + std::to_string(info.dwMinorVersion) + "." + std::to_string(info.dwBuildNumber);
}

} // namespace

void InstallCrashHandler() {
    const std::wstring dir = core::Join(BaseDir(), L"crashes");
    core::EnsureDirectory(dir);
    // At most kKeptDumps stay: the oldest go now, so the dump this run may write is the last one. Names carry the date.
    std::vector<std::wstring> dumps;
    WIN32_FIND_DATAW found;
    if (const HANDLE find = FindFirstFileW(core::Join(dir, L"*.dmp").c_str(), &found); find != INVALID_HANDLE_VALUE) {
        do dumps.push_back(found.cFileName);
        while (FindNextFileW(find, &found));
        FindClose(find);
    }
    std::sort(dumps.begin(), dumps.end(), std::greater<>());
    for (size_t i = kKeptDumps - 1; i < dumps.size(); ++i) DeleteFileW(core::Join(dir, dumps[i].c_str()).c_str());
    wcsncpy_s(gDumpDir, dir.c_str(), _TRUNCATE);
    SetUnhandledExceptionFilter(OnCrash);
}

bool HasNewCrash() {
    const std::wstring dir = core::Join(BaseDir(), L"crashes");
    WIN32_FIND_DATAW found;
    const HANDLE find = FindFirstFileW(core::Join(dir, L"*.dmp").c_str(), &found);
    if (find == INVALID_HANDLE_VALUE) return false;
    bool fresh = false;
    do {
        const std::wstring name = found.cFileName;
        if (name.size() > 9 && name.compare(name.size() - 9, 9, L".seen.dmp") == 0) continue;
        const std::wstring seen = name.substr(0, name.size() - 4) + L".seen.dmp";
        MoveFileW(core::Join(dir, name.c_str()).c_str(), core::Join(dir, seen.c_str()).c_str());
        fresh = true;
    } while (FindNextFileW(find, &found));
    FindClose(find);
    return fresh;
}

std::wstring BuildReport() {
    const std::wstring base = BaseDir();
    const std::wstring reports = core::Join(base, L"reports");
    const std::wstring stage = core::Join(reports, L"stage");
    core::EnsureDirectory(stage);

    WIN32_FIND_DATAW found;
    // Before, so what a failed earlier report left behind does not travel with this one; after, so no copy of the dump lingers.
    const auto clearStage = [&] {
        if (const HANDLE find = FindFirstFileW(core::Join(stage, L"*").c_str(), &found); find != INVALID_HANDLE_VALUE) {
            do {
                if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW(core::Join(stage, found.cFileName).c_str());
            } while (FindNextFileW(find, &found));
            FindClose(find);
        }
    };
    clearStage();

    if (const wchar_t* log = core::LogPath()) CopyFileW(log, core::Join(stage, L"bruma.log").c_str(), FALSE);
    CopyFileW(core::Join(base, L"crashes.txt").c_str(), core::Join(stage, L"crashes.txt").c_str(), FALSE);
    const std::wstring dumps = core::Join(base, L"crashes");
    if (const HANDLE find = FindFirstFileW(core::Join(dumps, L"*.dmp").c_str(), &found); find != INVALID_HANDLE_VALUE) {
        do {
            CopyFileW(core::Join(dumps, found.cFileName).c_str(), core::Join(stage, found.cFileName).c_str(), FALSE);
        } while (FindNextFileW(find, &found));
        FindClose(find);
    }
    WriteText(core::Join(stage, L"info.txt"),
              std::string("Bruma ") + BRUMA_VERSION + "\r\nWindows " + WindowsBuild() + "\r\n");

    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t name[64];
    swprintf_s(name, L"bruma-report-%04d%02d%02d-%02d%02d%02d.zip", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    const std::wstring zip = core::Join(reports, name);

    wchar_t system[MAX_PATH];
    int code = -1;
    if (GetSystemDirectoryW(system, MAX_PATH) != 0) {
        code = Run(L"\"" + std::wstring(system) + L"\\tar.exe\" -a -c -f \"" + zip + L"\" -C \"" + stage + L"\" .");
    }
    clearStage();
    return code == 0 ? zip : std::wstring();
}

std::wstring IssueUrl(bool crash) {
    return std::wstring(L"https://github.com/DavidRaveloU/Bruma/issues/new?template=") +
           (crash ? L"crash_report.yml" : L"bug_report.yml") + L"&version=" + Widen(BRUMA_VERSION);
}

} // namespace bruma::platform

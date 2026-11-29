#include "platform/startup_task.h"

#include <windows.h>

#include <cstdio>
#include <string>

namespace bruma::platform {
namespace {

constexpr wchar_t kTaskName[] = L"Bruma";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

std::wstring Escape(const std::wstring& text) {
    std::wstring out;
    for (const wchar_t ch : text) {
        switch (ch) {
        case L'&': out += L"&amp;"; break;
        case L'<': out += L"&lt;"; break;
        case L'>': out += L"&gt;"; break;
        default: out += ch;
        }
    }
    return out;
}

std::wstring Env(const wchar_t* name) {
    wchar_t buffer[256];
    const DWORD n = GetEnvironmentVariableW(name, buffer, 256);
    return n > 0 && n < 256 ? std::wstring(buffer, n) : std::wstring();
}

// Runs schtasks.exe without a console window and returns its exit code (-1 when it did not run).
int RunSchtasks(const std::wstring& arguments) {
    wchar_t system[MAX_PATH];
    if (GetSystemDirectoryW(system, MAX_PATH) == 0) return -1;
    std::wstring command = L"\"" + std::wstring(system) + L"\\schtasks.exe\" " + arguments;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
        return -1;
    }
    DWORD code = static_cast<DWORD>(-1);
    if (WaitForSingleObject(process.hProcess, 20000) == WAIT_OBJECT_0) GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}

bool CreateTask() {
    wchar_t exe[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return false;
    const std::wstring user = Escape(Env(L"USERDOMAIN") + L"\\" + Env(L"USERNAME"));

    const std::wstring xml =
        L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">"
        L"<Triggers><LogonTrigger><Enabled>true</Enabled><UserId>" + user + L"</UserId></LogonTrigger></Triggers>"
        L"<Principals><Principal id=\"Author\"><UserId>" + user + L"</UserId><LogonType>InteractiveToken</LogonType>"
        L"<RunLevel>LeastPrivilege</RunLevel></Principal></Principals>"
        L"<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
        L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries><StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
        L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit><StartWhenAvailable>true</StartWhenAvailable></Settings>"
        L"<Actions Context=\"Author\"><Exec><Command>" + Escape(exe) + L"</Command></Exec></Actions></Task>";

    wchar_t temp[MAX_PATH];
    if (GetTempPathW(MAX_PATH, temp) == 0) return false;
    const std::wstring file = std::wstring(temp) + L"bruma-startup-task.xml";
    FILE* out = nullptr;
    if (_wfopen_s(&out, file.c_str(), L"wb") != 0 || !out) return false;
    const wchar_t bom = 0xFEFF; // Task Scheduler wants the XML as UTF-16 with a byte order mark
    fwrite(&bom, sizeof(bom), 1, out);
    fwrite(xml.data(), sizeof(wchar_t), xml.size(), out);
    fclose(out);

    const int code = RunSchtasks(L"/Create /TN " + std::wstring(kTaskName) + L" /XML \"" + file + L"\" /F");
    DeleteFileW(file.c_str());
    return code == 0;
}

} // namespace

bool SetStartWithSystem(bool enable) {
    RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kTaskName); // the installer's older entry; absent is fine
    if (enable) return CreateTask();
    // Deleting a task that is not there fails, and that is the state we want.
    RunSchtasks(L"/Delete /TN " + std::wstring(kTaskName) + L" /F");
    return true;
}

} // namespace bruma::platform

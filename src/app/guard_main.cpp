// BrumaGuard: waits for a Bruma process to end and, if it left Windows'
// notification banners switched off (killed from Task Manager, crashed), puts them
// back at once. Bruma starts it the first time it changes anything. A clean exit has
// already restored everything, so by then there is nothing left for it to do.
#include <windows.h>

#include <cstdlib>

#include "core/log.h"
#include "platform/toast_suppressor.h"

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR commandLine, int) {
    using namespace bruma;

    const DWORD pid = commandLine ? static_cast<DWORD>(_wtoi(commandLine)) : 0;
    if (pid == 0) return 1;

    // A process that is already gone cannot be opened, which is as good as ended.
    if (HANDLE bruma = OpenProcess(SYNCHRONIZE, FALSE, pid)) {
        WaitForSingleObject(bruma, INFINITE);
        CloseHandle(bruma);
    }

    // A new Bruma may already be running; the banners are its now, not ours to undo.
    HANDLE singleton = CreateMutexW(nullptr, TRUE, L"Local\\Bruma.Bar.Singleton");
    const bool taken = singleton && GetLastError() == ERROR_ALREADY_EXISTS;
    if (singleton) CloseHandle(singleton);
    if (taken) return 0;

    platform::ToastSuppressor suppressor;
    suppressor.Repair();
    core::Log(L"guard: bruma ended, banners repaired");
    return 0;
}

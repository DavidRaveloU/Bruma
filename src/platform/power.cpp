#include "platform/power.h"

#include <windows.h>

#include <powrprof.h>

#include "core/log.h"

namespace bruma::platform {

namespace {

// ExitWindowsEx needs the shutdown privilege in the token; it is present but
// disabled by default for an ordinary user.
bool EnableShutdownPrivilege() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        return false;
    }
    TOKEN_PRIVILEGES privileges{};
    privileges.PrivilegeCount = 1;
    privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    const bool found =
        LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privileges.Privileges[0].Luid) != FALSE;
    // AdjustTokenPrivileges reports success even when it assigned nothing; only
    // GetLastError says whether the privilege was really held.
    const bool adjusted = found && AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr,
                                                         nullptr) != FALSE &&
                          GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return adjusted;
}

bool Exit(UINT flags) {
    if (!EnableShutdownPrivilege()) core::Log(L"power: shutdown privilege not granted");
    // Planned, so the event log records a deliberate action, not an unexpected one.
    if (!ExitWindowsEx(flags, SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED)) {
        core::Log(L"power: ExitWindowsEx failed %lu", GetLastError());
        return false;
    }
    return true;
}

} // namespace

bool HibernateAvailable() {
    SYSTEM_POWER_CAPABILITIES capabilities{};
    return GetPwrCapabilities(&capabilities) && capabilities.HiberFilePresent &&
           capabilities.SystemS4;
}

bool Perform(core::PowerAction action) {
    switch (action) {
    case core::PowerAction::Lock:
        return LockWorkStation() != FALSE;
    case core::PowerAction::Sleep:
    case core::PowerAction::Hibernate: {
        EnableShutdownPrivilege();
        const bool hibernate = action == core::PowerAction::Hibernate;
        if (!SetSuspendState(hibernate ? TRUE : FALSE, FALSE, FALSE)) {
            core::Log(L"power: SetSuspendState failed %lu", GetLastError());
            return false;
        }
        return true;
    }
    case core::PowerAction::Restart:
        return Exit(EWX_REBOOT);
    case core::PowerAction::ShutDown:
        // Hybrid is what the Start menu does: it keeps fast startup working.
        return Exit(EWX_POWEROFF | EWX_HYBRID_SHUTDOWN);
    case core::PowerAction::SignOut:
        return Exit(EWX_LOGOFF);
    }
    return false;
}

} // namespace bruma::platform

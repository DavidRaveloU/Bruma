#include "platform/mic_privacy.h"

#include <windows.h>
#include <tlhelp32.h>
#include <wtsapi32.h>

#include <algorithm>
#include <vector>

#include "core/privacy.h"

namespace bruma::platform {

namespace {

constexpr wchar_t kStore[] =
    L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\microphone";

unsigned long long FileTimeValue(const FILETIME& ft) {
    return (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

// When this logon session began: the later of the machine's boot and the user's logon, so
// a restart, a sign-out and a Fast Startup shutdown (which keeps the kernel but not the
// session) all end what was recorded before them. 0 when neither can be read.
unsigned long long SessionStart() {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    const unsigned long long uptime = GetTickCount64() * 10000ULL;
    const unsigned long long current = FileTimeValue(now);
    unsigned long long since = current > uptime ? current - uptime : 0;

    WTSINFOW* info = nullptr;
    DWORD bytes = 0;
    if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfo,
                                    reinterpret_cast<LPWSTR*>(&info), &bytes) &&
        info) {
        since = (std::max)(since, static_cast<unsigned long long>(info->LogonTime.QuadPart));
        WTSFreeMemory(info);
    }
    return since;
}

// A REG_QWORD, or false when absent or not 8 bytes: a short value must not be read as
// zero and taken for "not stopped".
bool ReadQword(HKEY key, const wchar_t* name, unsigned long long& out) {
    DWORD type = 0;
    unsigned long long value = 0;
    DWORD size = sizeof(value);
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(&value), &size) !=
            ERROR_SUCCESS ||
        type != REG_QWORD || size != sizeof(value)) {
        return false;
    }
    out = value;
    return true;
}

bool EntryInUse(HKEY key, unsigned long long since) {
    unsigned long long start = 0;
    unsigned long long stop = 0;
    if (!ReadQword(key, L"LastUsedTimeStop", stop)) return false;
    if (!ReadQword(key, L"LastUsedTimeStart", start)) return false;
    return core::CapabilityInUse(start, stop, since);
}

// Whether a program with this executable is running. A killed program leaves its entry
// as "in use" with a start in this session, which only this can tell from a live one.
bool ProgramRunning(const std::wstring& path) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return true; // cannot tell: believe the registry
    bool found = false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more && !found;
         more = Process32NextW(snapshot, &entry)) {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) continue;
        wchar_t image[MAX_PATH * 2];
        DWORD length = static_cast<DWORD>(std::size(image));
        if (QueryFullProcessImageNameW(process, 0, image, &length)) {
            found = _wcsicmp(image, path.c_str()) == 0;
        }
        CloseHandle(process);
    }
    CloseHandle(snapshot);
    return found;
}

// The name the program gives itself ("Helium"), from its version resource, falling back to
// the file name when it has none.
std::wstring ProgramTitle(const std::wstring& path, const std::wstring& fallback) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (size == 0) return fallback;
    std::vector<unsigned char> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return fallback;

    struct Translation { WORD language, codePage; };
    Translation* translation = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation",
                        reinterpret_cast<LPVOID*>(&translation), &length) ||
        length < sizeof(Translation)) {
        return fallback;
    }
    for (const wchar_t* field : {L"ProductName", L"FileDescription"}) {
        wchar_t query[96];
        swprintf_s(query, L"\\StringFileInfo\\%04x%04x\\%s", translation->language,
                   translation->codePage, field);
        wchar_t* value = nullptr;
        UINT valueLength = 0;
        if (VerQueryValueW(data.data(), query, reinterpret_cast<LPVOID*>(&value), &valueLength) &&
            value && valueLength > 1 && value[0] != L'\0') {
            return value;
        }
    }
    return fallback;
}

// The first app under `root` (the store of one hive) that is really using the microphone.
bool FindUser(HKEY root, unsigned long long since, std::wstring& app) {
    HKEY store = nullptr;
    if (RegOpenKeyExW(root, kStore, 0, KEY_READ | KEY_WOW64_64KEY, &store) != ERROR_SUCCESS) {
        return false;
    }
    bool found = false;
    wchar_t name[512];
    for (DWORD i = 0; !found; ++i) {
        DWORD length = static_cast<DWORD>(std::size(name));
        if (RegEnumKeyExW(store, i, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            break;
        }
        HKEY app_key = nullptr;
        if (RegOpenKeyExW(store, name, 0, KEY_READ | KEY_WOW64_64KEY, &app_key) != ERROR_SUCCESS) {
            continue;
        }
        if (_wcsicmp(name, L"NonPackaged") == 0) {
            // Desktop apps, one key each, named by the path of the program.
            wchar_t sub[1024];
            for (DWORD j = 0; !found; ++j) {
                DWORD subLength = static_cast<DWORD>(std::size(sub));
                if (RegEnumKeyExW(app_key, j, sub, &subLength, nullptr, nullptr, nullptr, nullptr) !=
                    ERROR_SUCCESS) {
                    break;
                }
                HKEY desktop = nullptr;
                if (RegOpenKeyExW(app_key, sub, 0, KEY_READ | KEY_WOW64_64KEY, &desktop) != ERROR_SUCCESS) {
                    continue;
                }
                if (EntryInUse(desktop, since) && ProgramRunning(core::ConsentKeyToPath(sub))) {
                    app = ProgramTitle(core::ConsentKeyToPath(sub), core::ConsentAppName(sub));
                    found = true;
                }
                RegCloseKey(desktop);
            }
        } else if (EntryInUse(app_key, since)) {
            app = core::ConsentPackageTitle(name);
            found = true;
        }
        RegCloseKey(app_key);
    }
    RegCloseKey(store);
    return found;
}

} // namespace

bool MicPrivacy::Poll() {
    if (!sinceKnown_) {
        since_ = SessionStart();
        sinceKnown_ = true;
    }
    std::wstring app;
    bool inUse = FindUser(HKEY_CURRENT_USER, since_, app);
    if (!inUse) inUse = FindUser(HKEY_LOCAL_MACHINE, since_, app);
    const bool changed = inUse != inUse_ || app != app_;
    inUse_ = inUse;
    app_ = app;
    return changed;
}

} // namespace bruma::platform

#include "platform/folder_verb.h"

#include <windows.h>

#include "core/folder_verb.h"
#include "core/log.h"

namespace bruma::platform {

namespace {

constexpr const wchar_t* kClasses[] = {L"Directory", L"Drive"};
constexpr wchar_t kSaved[] = L"Software\\Bruma\\FolderVerb";

std::wstring VerbKey(const wchar_t* cls) { return std::wstring(L"Software\\Classes\\") + cls + L"\\shell\\open"; }

bool Read(const std::wstring& key, const wchar_t* name, std::wstring& out) {
    wchar_t buffer[2048];
    DWORD size = sizeof(buffer);
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS) return false;
    out = buffer;
    return true;
}

bool Write(const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    HKEY handle = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &handle, nullptr) != ERROR_SUCCESS) return false;
    const bool ok = RegSetValueExW(handle, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    RegCloseKey(handle);
    return ok;
}

bool Exists(const std::wstring& key, const wchar_t* name) {
    return RegGetValueW(HKEY_CURRENT_USER, key.c_str(), name, RRF_RT_ANY, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

} // namespace

void InstallFolderVerb(const std::wstring& exe) {
    const std::wstring ours = core::FolderVerbCommand(exe);
    for (const wchar_t* cls : kClasses) {
        const std::wstring command = VerbKey(cls) + L"\\command";
        if (Exists(command, L"DelegateExecute")) { // that one is not a command line: it cannot be replaced by writing one
            core::Log(L"folder verb: %ls opens through a delegate, left alone", cls);
            continue;
        }
        std::wstring current;
        const bool had = Read(command, nullptr, current);
        if (had && current == ours) continue;
        if (!(had && core::IsBrumaFolderVerb(current))) { // an older Bruma's own verb is not worth keeping
            Write(kSaved, cls, had ? current : L"");
            Write(kSaved, (std::wstring(cls) + L".had").c_str(), had ? L"1" : L"0");
        }
        if (!Write(command, nullptr, ours)) core::Log(L"folder verb: could not write the %ls verb", cls);
    }
}

void RemoveFolderVerb() {
    for (const wchar_t* cls : kClasses) {
        const std::wstring command = VerbKey(cls) + L"\\command";
        std::wstring current;
        if (!Read(command, nullptr, current) || !core::IsBrumaFolderVerb(current)) continue; // someone else's now
        std::wstring saved, had;
        Read(kSaved, cls, saved);
        Read(kSaved, (std::wstring(cls) + L".had").c_str(), had);
        if (had == L"1" && !saved.empty()) {
            Write(command, nullptr, saved);
        } else {
            RegDeleteTreeW(HKEY_CURRENT_USER, VerbKey(cls).c_str()); // Bruma made it: nothing was there before
        }
    }
    RegDeleteTreeW(HKEY_CURRENT_USER, kSaved);
}

std::wstring ReplacedFolderCommand() {
    std::wstring saved, had;
    if (Read(kSaved, L"Directory.had", had) && had == L"1" && Read(kSaved, L"Directory", saved)) return saved;
    return L"";
}

} // namespace bruma::platform

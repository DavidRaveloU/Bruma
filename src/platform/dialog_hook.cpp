#include "platform/dialog_hook.h"

#include <windows.h>

namespace bruma::platform {

namespace {

// FileOpenDialog and FileSaveDialog, the classes comdlg32 serves.
constexpr const wchar_t* kClasses[] = {L"{DC1C5A9C-E88A-4dde-A5A1-60F82A20AEF7}", L"{C0B4E2F3-BA21-4773-8DBA-335EC946EB8B}"};

std::wstring ServerKey(const wchar_t* root, const wchar_t* clsid) {
    return std::wstring(root) + L"\\CLSID\\" + clsid + L"\\InprocServer32";
}

std::wstring ReadDefault(const std::wstring& key) {
    wchar_t buffer[1024];
    DWORD size = sizeof(buffer);
    if (RegGetValueW(HKEY_CURRENT_USER, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS) return L"";
    return buffer;
}

bool SameFile(const std::wstring& a, const std::wstring& b) { return !a.empty() && _wcsicmp(a.c_str(), b.c_str()) == 0; }

} // namespace

bool EnableDialogHook(const std::wstring& dllPath, const wchar_t* classesRoot) {
    if (dllPath.empty() || GetFileAttributesW(dllPath.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    for (const wchar_t* clsid : kClasses) {
        const std::wstring key = ServerKey(classesRoot, clsid);
        HKEY handle = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, key.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &handle, nullptr) != ERROR_SUCCESS) return false;
        const wchar_t model[] = L"Apartment";
        const bool ok = RegSetValueExW(handle, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(dllPath.c_str()),
                                       static_cast<DWORD>((dllPath.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS &&
                        RegSetValueExW(handle, L"ThreadingModel", 0, REG_SZ, reinterpret_cast<const BYTE*>(model), sizeof(model)) == ERROR_SUCCESS;
        RegCloseKey(handle);
        if (!ok) return false;
    }
    return true;
}

bool DisableDialogHook(const std::wstring& dllPath, const wchar_t* classesRoot) {
    bool ok = true;
    for (const wchar_t* clsid : kClasses) {
        const std::wstring key = ServerKey(classesRoot, clsid);
        const std::wstring current = ReadDefault(key);
        if (current.empty()) continue;                // nothing of ours
        if (!SameFile(current, dllPath)) { ok = false; continue; } // somebody else's: left alone
        const std::wstring classKey = std::wstring(classesRoot) + L"\\CLSID\\" + clsid;
        if (RegDeleteTreeW(HKEY_CURRENT_USER, classKey.c_str()) != ERROR_SUCCESS) ok = false;
    }
    return ok;
}

void RemoveStaleDialogHook(const wchar_t* classesRoot) {
    for (const wchar_t* clsid : kClasses) {
        const std::wstring current = ReadDefault(ServerKey(classesRoot, clsid));
        if (current.empty() || GetFileAttributesW(current.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
        RegDeleteTreeW(HKEY_CURRENT_USER, (std::wstring(classesRoot) + L"\\CLSID\\" + clsid).c_str());
    }
}

bool DialogHookEnabled(const std::wstring& dllPath, const wchar_t* classesRoot) {
    for (const wchar_t* clsid : kClasses) {
        if (!SameFile(ReadDefault(ServerKey(classesRoot, clsid)), dllPath)) return false;
    }
    return true;
}

} // namespace bruma::platform

#include "platform/dialog_hook.h"

#include <windows.h>

#include <algorithm>
#include <vector>

#include "core/i18n.h"
#include "core/paths.h"
#include "platform/text_file.h"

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

std::wstring EnsureDialogProgramList() {
    using core::i18n::Tr;
    const std::wstring folder = core::Join(core::RoamingAppData(), L"Bruma");
    const std::wstring list = core::Join(folder, L"dialog-programs.txt");
    if (GetFileAttributesW(list.c_str()) == INVALID_FILE_ATTRIBUTES) {
        core::EnsureDirectory(folder);
        WriteTextFile(list, std::wstring(Tr(L"# Programs whose Open and Save dialogs use Bruma's explorer, one per line.")) + L"\n" +
                                Tr(L"# \"*\" is every program; \"-name.exe\" leaves one out. Hold Shift on a dialog for the system one.") +
                                L"\nnotepad.exe\n");
    }
    return list;
}

namespace {
// The lines of the list, without line ends.
std::vector<std::wstring> ListLines(const std::wstring& path) {
    std::wstring text;
    std::vector<std::wstring> lines;
    if (!ReadTextFile(path, text, 64 * 1024)) return lines;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        while (!line.empty() && line.back() == L'\r') line.pop_back();
        lines.push_back(line);
        start = end + 1;
    }
    return lines;
}
bool IsAll(const std::wstring& line) { return line == L"*"; }
} // namespace

bool DialogProgramsAll() {
    // Reading never writes: a user who never turned the dialogs on gets no file.
    for (const std::wstring& line : ListLines(core::Join(core::Join(core::RoamingAppData(), L"Bruma"), L"dialog-programs.txt"))) {
        if (IsAll(line)) return true;
    }
    return false;
}

bool SetDialogProgramsAll(bool all) {
    const std::wstring path = EnsureDialogProgramList();
    std::vector<std::wstring> lines = ListLines(path);
    lines.erase(std::remove_if(lines.begin(), lines.end(), IsAll), lines.end());
    if (all) {
        size_t at = 0;
        while (at < lines.size() && !lines[at].empty() && lines[at][0] == L'#') ++at; // after the comments
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(at), L"*");
    }
    std::wstring text;
    for (const std::wstring& line : lines) text += line + L"\n";
    return WriteTextFile(path, text);
}

} // namespace bruma::platform

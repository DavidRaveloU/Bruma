// BrumaSetup: installs, updates and removes Bruma for the current user. No admin rights: everything
// goes to %LOCALAPPDATA% and HKCU.
//
//   BrumaSetup.exe                 install the files that sit beside this exe, or the package appended to it
//                                  (the single-file installer, Bruma-Setup-<version>.exe, built by tools/package.ps1)
//   BrumaSetup.exe --update        download the newest release from GitHub, check it, install it
//   BrumaSetup.exe --uninstall     remove Bruma (settings under %APPDATA% are kept)
//   BrumaSetup.exe --dialogs-on    Open/Save dialogs of the programs in %APPDATA%\Bruma\dialog-programs.txt
//                                  use Bruma's explorer (HKCU only); --dialogs-off puts the system ones back
//
// Options: --silent (no window, no questions; the exit code says how it went), --dir <folder>
// (install somewhere else), --no-system (no shortcut, autostart or uninstall entry),
// --no-launch (do not start Bruma afterwards), --no-autostart (do not start with Windows),
// --no-explorer (turn Bruma's file explorer off in the user's settings), --source <folder> (install from there),
// --zip <file> --sha256 <hex> (update from a release zip already downloaded; it is still
// checked against the digest given), --force (update even when the release is not newer).
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "bruma_version.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/release_info.h"
#include "core/version.h"
#include "platform/settings_store.h"
#include "platform/ui_language.h"
#include "platform/dialog_hook.h"
#include "platform/text_file.h"
#include "platform/package_fetch.h"
#include "setup/wizard_ui.h"

// Visual styles for the progress bar and button.
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

using bruma::core::i18n::Format;
using bruma::core::i18n::Tr;
using Microsoft::WRL::ComPtr;

constexpr wchar_t kBarClass[] = L"BrumaBar";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Bruma";
constexpr wchar_t kAppName[] = L"Bruma";
constexpr long long kMaxZip = 128LL * 1024 * 1024;

// What a release carries. The installer copies exactly these, never what an archive happens to hold.
const wchar_t* const kPayload[] = {L"Bruma.exe", L"BrumaGuard.exe", L"BrumaSetup.exe", L"BrumaDialog.dll", L"version.txt"};

enum class Mode { Install, Update, Uninstall, DialogsOn, DialogsOff };

struct Options {
    Mode mode = Mode::Install;
    bool silent = false;
    bool noSystem = false;
    bool noLaunch = false;
    bool autostart = true;
    bool useExplorer = true;
    bool force = false;
    std::wstring dir;
    std::wstring source;
    std::wstring zip;
    std::string sha256;
    std::wstring preview; // --preview <folder>: draw the wizard pages there and exit
};

// ---------------------------------------------------------------- small helpers

std::wstring Lower(std::wstring text) {
    for (wchar_t& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

std::wstring ExeFolder() {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring folder(path, n);
    folder.resize(folder.find_last_of(L'\\'));
    return folder;
}

std::wstring Combine(const std::wstring& folder, const std::wstring& leaf) { return folder + L"\\" + leaf; }

bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring DefaultDir() { return Combine(Combine(bruma::core::LocalAppData(), L"Programs"), L"Bruma"); }

std::string Narrow(const std::wstring& wide) {
    std::string out;
    for (const wchar_t c : wide) out += c < 128 ? static_cast<char>(c) : '?';
    return out;
}

std::wstring Widen(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }

// The text of version.txt's first line ("0.2.0"), or "".
std::wstring ReadVersionFile(const std::wstring& folder) {
    HANDLE file = CreateFileW(Combine(folder, L"version.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    char buffer[64] = {};
    DWORD read = 0;
    ReadFile(file, buffer, sizeof(buffer) - 1, &read, nullptr);
    CloseHandle(file);
    std::string text(buffer, read);
    const size_t end = text.find_first_of("\r\n");
    if (end != std::string::npos) text.resize(end);
    return Widen(text);
}

// ---------------------------------------------------------------- running processes

bool InFolder(HANDLE process, const std::wstring& folder) {
    wchar_t path[MAX_PATH];
    DWORD size = MAX_PATH;
    if (!QueryFullProcessImageNameW(process, 0, path, &size)) return false;
    const std::wstring prefix = Lower(folder) + L"\\";
    return Lower(std::wstring(path, size)).compare(0, prefix.size(), prefix) == 0;
}

struct Running {
    DWORD pid;
    HANDLE handle;
};

// The processes of Bruma that run from `folder`: a second copy elsewhere is not ours to close.
std::vector<Running> FindRunning(const std::wstring& folder, const wchar_t* exeName) {
    std::vector<Running> found;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return found;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry)) {
        if (_wcsicmp(entry.szExeFile, exeName) != 0) continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE | PROCESS_TERMINATE, FALSE, entry.th32ProcessID);
        if (!process) continue;
        if (InFolder(process, folder)) found.push_back({entry.th32ProcessID, process});
        else CloseHandle(process);
    }
    CloseHandle(snapshot);
    return found;
}

struct CloseContext {
    std::vector<DWORD> pids;
};

BOOL CALLBACK AskBarToClose(HWND window, LPARAM lParam) {
    wchar_t name[32] = {};
    GetClassNameW(window, name, 32);
    if (wcscmp(name, kBarClass) != 0) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    const auto* context = reinterpret_cast<const CloseContext*>(lParam);
    if (std::find(context->pids.begin(), context->pids.end(), pid) != context->pids.end()) {
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
    return TRUE;
}

void WaitOrKill(std::vector<Running>& processes, DWORD waitMs) {
    for (Running& p : processes) {
        if (WaitForSingleObject(p.handle, waitMs) != WAIT_OBJECT_0) TerminateProcess(p.handle, 0);
        WaitForSingleObject(p.handle, 3000);
        CloseHandle(p.handle);
    }
    processes.clear();
}

// Bruma is asked to close, so it ends cleanly; its guard then sees it end, puts the notification
// banners back and leaves. Only what does not answer in time is ended by force.
void CloseBruma(const std::wstring& folder) {
    std::vector<Running> bar = FindRunning(folder, L"Bruma.exe");
    if (!bar.empty()) {
        CloseContext context;
        for (const Running& p : bar) context.pids.push_back(p.pid);
        EnumWindows(AskBarToClose, reinterpret_cast<LPARAM>(&context));
        WaitOrKill(bar, 10000);
    }
    std::vector<Running> guard = FindRunning(folder, L"BrumaGuard.exe");
    WaitOrKill(guard, 5000);
}

void StartBruma(const std::wstring& folder) {
    std::wstring command = L"\"" + Combine(folder, L"Bruma.exe") + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &startup, &info)) {
        CloseHandle(info.hThread);
        CloseHandle(info.hProcess);
    }
}

// ---------------------------------------------------------------- the files

// Copies the payload from `source` to `dir`. Each existing file is first renamed to "<name>.old" (a
// running exe can be renamed, not overwritten); if anything fails, every rename is undone and
// every new file removed, so the install is as it was. On success the ".old" files are removed
// as far as they can be (the exe that is running keeps its own until it exits).
bool CopyPayload(const std::wstring& source, const std::wstring& dir, std::wstring& error) {
    struct Step {
        std::wstring target;
        bool renamed = false;
        bool copied = false;
    };
    for (const wchar_t* name : kPayload) {
        if (!Exists(Combine(source, name))) {
            error = Format(Tr(L"The package has no {0}."), {name});
            return false;
        }
    }
    if (!bruma::core::EnsureDirectory(dir)) {
        error = Tr(L"The install folder could not be created.");
        return false;
    }
    std::vector<Step> steps;
    bool ok = true;
    for (const wchar_t* name : kPayload) {
        steps.push_back({Combine(dir, name)});
        Step& now = steps.back();
        const std::wstring old = now.target + L".old";
        if (Exists(now.target)) {
            DeleteFileW(old.c_str());
            if (!MoveFileExW(now.target.c_str(), old.c_str(), 0)) {
                error = Format(Tr(L"Could not replace {0} (is it in use?)."), {name});
                ok = false;
                break;
            }
            now.renamed = true;
        }
        // Marked before the copy: a copy that fails half way leaves a partial file to remove.
        now.copied = true;
        if (!CopyFileW(Combine(source, name).c_str(), now.target.c_str(), FALSE)) {
            error = Format(Tr(L"Could not write {0}."), {name});
            ok = false;
            break;
        }
    }
    if (!ok) {
        for (auto it = steps.rbegin(); it != steps.rend(); ++it) {
            if (it->copied) DeleteFileW(it->target.c_str());
            if (it->renamed) MoveFileExW((it->target + L".old").c_str(), it->target.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
        bruma::core::Log(L"setup: copy failed, previous files restored");
        return false;
    }
    for (const Step& step : steps) DeleteFileW((step.target + L".old").c_str());
    return true;
}

// Leftovers of an earlier update that could not be deleted while its exe ran.
void SweepOld(const std::wstring& dir) {
    for (const wchar_t* name : kPayload) DeleteFileW((Combine(dir, name) + L".old").c_str());
}

// ---------------------------------------------------------------- shortcut, autostart, uninstall entry

std::wstring ShortcutPath() {
    PWSTR programs = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Programs, 0, nullptr, &programs)) && programs) {
        path = Combine(programs, L"Bruma.lnk");
    }
    CoTaskMemFree(programs);
    return path;
}

bool WriteShortcut(const std::wstring& dir) {
    const std::wstring path = ShortcutPath();
    if (path.empty()) return false;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) || FAILED(link.As(&file))) {
        return false;
    }
    link->SetPath(Combine(dir, L"Bruma.exe").c_str());
    link->SetWorkingDirectory(dir.c_str());
    link->SetDescription(L"Bruma");
    return SUCCEEDED(file->Save(path.c_str(), TRUE));
}

bool SetString(HKEY key, const wchar_t* name, const std::wstring& value) {
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                          static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

// True when Bruma starts with Windows: its value under the Run key is there.
bool HasAutostart() {
    HKEY run = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &run) != ERROR_SUCCESS) return false;
    const bool has = RegQueryValueExW(run, kAppName, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
    RegCloseKey(run);
    return has;
}

bool RegisterSystem(const std::wstring& dir, const std::wstring& version, bool autostart) {
    bool ok = WriteShortcut(dir);

    HKEY run = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &run, nullptr) == ERROR_SUCCESS) {
        if (autostart) ok = SetString(run, kAppName, L"\"" + Combine(dir, L"Bruma.exe") + L"\"") && ok;
        else RegDeleteValueW(run, kAppName);
        RegCloseKey(run);
    } else {
        ok = false;
    }

    HKEY entry = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &entry, nullptr) == ERROR_SUCCESS) {
        const std::wstring setup = Combine(dir, L"BrumaSetup.exe");
        SetString(entry, L"DisplayName", kAppName);
        SetString(entry, L"DisplayVersion", version);
        SetString(entry, L"Publisher", L"DavidRaveloU");
        SetString(entry, L"URLInfoAbout", L"https://github.com/DavidRaveloU/Bruma");
        SetString(entry, L"HelpLink", L"https://github.com/DavidRaveloU/Bruma/issues");
        SetString(entry, L"InstallLocation", dir);
        SetString(entry, L"DisplayIcon", Combine(dir, L"Bruma.exe"));
        SetString(entry, L"UninstallString", L"\"" + setup + L"\" --uninstall");
        const DWORD one = 1;
        RegSetValueExW(entry, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));
        RegSetValueExW(entry, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));
        RegCloseKey(entry);
    } else {
        ok = false;
    }
    return ok;
}

void UnregisterSystem() {
    DeleteFileW(ShortcutPath().c_str());
    HKEY run = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &run) == ERROR_SUCCESS) {
        RegDeleteValueW(run, kAppName);
        RegCloseKey(run);
    }
    RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
}

// ---------------------------------------------------------------- the three jobs

// Reports to the window (or nowhere, when silent): a line of text and how far along, 0 to 100.
struct Report {
    void (*sink)(const std::wstring& text, int percent) = nullptr;
    void Say(const std::wstring& text, int percent) const {
        bruma::core::Log(L"setup: %ls", text.c_str());
        if (sink) sink(text, percent);
    }
};

bool DoInstall(const Options& options, const std::wstring& dir, const std::wstring& source, const Report& report,
               std::wstring& error) {
    report.Say(Tr(L"Closing Bruma..."), 10);
    CloseBruma(dir);
    if (!options.useExplorer) { // after Bruma is closed, so it cannot write its own copy of the settings over this one
        bruma::platform::SettingsStore settings;
        settings.Load();
        settings.Change("explorer.enabled", "0");
    }
    report.Say(Tr(L"Copying files..."), 40);
    // While the dll is renamed and copied a program creating a dialog would find it missing: the hook is
    // lifted for the copy and put back after, as it was.
    const std::wstring dialogDll = Combine(dir, L"BrumaDialog.dll");
    const bool hookWasOn = bruma::platform::DialogHookEnabled(dialogDll);
    if (hookWasOn) bruma::platform::DisableDialogHook(dialogDll);
    const bool copied = CopyPayload(source, dir, error);
    if (hookWasOn && Exists(dialogDll)) bruma::platform::EnableDialogHook(dialogDll);
    if (!copied) return false;
    const std::wstring version = ReadVersionFile(dir);
    if (!options.noSystem) {
        report.Say(Tr(L"Registering Bruma..."), 75);
        if (!RegisterSystem(dir, version, options.autostart))bruma::core::Log(L"setup: the shortcut or the registry entries were not all written");
    }
    SweepOld(dir);
    if (!options.noLaunch) {
        report.Say(Tr(L"Starting Bruma..."), 95);
        StartBruma(dir);
    }
    report.Say(version.empty() ? std::wstring(Tr(L"Bruma is installed.")) : Format(Tr(L"Bruma {0} is installed."), {version}), 100);
    return true;
}

// A fresh temporary folder, "%TEMP%\bruma-setup-<tick>".
std::wstring TempWork() {
    wchar_t temp[MAX_PATH];
    const DWORD n = GetTempPathW(MAX_PATH, temp);
    const std::wstring path = std::wstring(temp, n) + L"bruma-setup-" + std::to_wstring(GetTickCount64());
    return bruma::core::EnsureDirectory(path) ? path : std::wstring();
}

void RemoveTree(const std::wstring& folder) {
    if (folder.empty()) return;
    std::wstring from = folder;
    from.push_back(L'\0');
    SHFILEOPSTRUCTW op{};
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    op.fFlags = FOF_NO_UI | FOF_SILENT | FOF_NOCONFIRMATION;
    SHFileOperationW(&op);
}

// The single-file installer is this exe with the release zip appended and a 16 byte trailer: "BRUMAPKG" and
// the zip's size (u64, little endian). Writes that zip to `zip`; false when this exe carries none.
bool SaveEmbeddedZip(const std::wstring& zip) {
    constexpr char kMagic[8] = {'B', 'R', 'U', 'M', 'A', 'P', 'K', 'G'};
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    const HANDLE in = CreateFileW(self, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (in == INVALID_HANDLE_VALUE) return false;
    bool ok = false;
    HANDLE out = INVALID_HANDLE_VALUE;
    do {
        LARGE_INTEGER total{}, at{};
        unsigned char tail[16];
        DWORD got = 0;
        if (!GetFileSizeEx(in, &total) || total.QuadPart <= 16) break;
        at.QuadPart = total.QuadPart - 16;
        if (!SetFilePointerEx(in, at, nullptr, FILE_BEGIN) || !ReadFile(in, tail, 16, &got, nullptr) || got != 16) break;
        if (memcmp(tail, kMagic, 8) != 0) break;
        unsigned long long size = 0;
        memcpy(&size, tail + 8, 8);
        if (size == 0 || size > static_cast<unsigned long long>(kMaxZip) || static_cast<long long>(size) > total.QuadPart - 16) break;
        at.QuadPart = total.QuadPart - 16 - static_cast<long long>(size);
        if (!SetFilePointerEx(in, at, nullptr, FILE_BEGIN)) break;
        out = CreateFileW(zip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (out == INVALID_HANDLE_VALUE) break;
        std::vector<char> buffer(64 * 1024);
        unsigned long long left = size;
        ok = true;
        while (left > 0 && ok) {
            const DWORD want = static_cast<DWORD>(std::min<unsigned long long>(left, buffer.size()));
            DWORD wrote = 0;
            ok = ReadFile(in, buffer.data(), want, &got, nullptr) && got == want && WriteFile(out, buffer.data(), got, &wrote, nullptr) && wrote == got;
            left -= got;
        }
    } while (false);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    CloseHandle(in);
    return ok;
}

bool DoUpdate(const Options& options, const std::wstring& dir, const Report& report, std::wstring& error) {
    std::string expected = options.sha256;
    std::wstring zip = options.zip;
    const std::wstring work = TempWork();
    if (work.empty()) {
        error = Tr(L"No temporary folder could be created.");
        return false;
    }
    bool ok = false;
    do {
        if (zip.empty()) {
            report.Say(Tr(L"Looking for the newest release..."), 3);
            bruma::core::ReleaseInfo release;
            int status = 0;
            if (!bruma::platform::FetchLatestRelease(release, &status)) {
                error = status == 404 || status == 200 ? Tr(L"There is no release to install.") : Tr(L"GitHub could not be reached.");
                break;
            }
            if (!options.force && !bruma::core::IsUpdate(BRUMA_VERSION, release.tag)) {
                error = Tr(L"Bruma is already up to date.");
                break;
            }
            if (release.sha256.empty()) {
                error = Tr(L"GitHub gave no checksum for this release, so it was not installed.");
                break;
            }
            expected = release.sha256;
            zip = Combine(work, Widen(release.assetName));
            const std::wstring downloading = Format(Tr(L"Downloading {0}..."), {Widen(release.tag)});
            report.Say(downloading, 5);
            const bool got = bruma::platform::DownloadFile(release.assetUrl, zip, kMaxZip, [&](long long done, long long total) {
                if (total > 0) report.Say(downloading, 5 + static_cast<int>(done * 30 / total));
            });
            if (!got) {
                error = Tr(L"The download failed.");
                break;
            }
        }
        report.Say(Tr(L"Checking the download..."), 38);
        const std::string normalised = bruma::core::NormaliseSha256(expected);
        if (normalised.empty() || bruma::platform::Sha256OfFile(zip) != normalised) {
            error = Tr(L"The download does not match its checksum. Nothing was installed.");
            break;
        }
        report.Say(Tr(L"Unpacking..."), 45);
        const std::wstring unpacked = Combine(work, L"files");
        if (!bruma::core::EnsureDirectory(unpacked) || !bruma::platform::ExtractZip(zip, unpacked)) {
            error = Tr(L"The package could not be unpacked.");
            break;
        }
        // The package is flat; a single top-level folder is tolerated.
        std::wstring source = unpacked;
        if (!Exists(Combine(source, L"Bruma.exe")) && Exists(Combine(Combine(source, L"Bruma"), L"Bruma.exe"))) {
            source = Combine(source, L"Bruma");
        }
        ok = DoInstall(options, dir, source, report, error);
    } while (false);
    RemoveTree(work);
    return ok;
}

bool DoUninstall(const Options& options, const std::wstring& dir, const Report& report, std::wstring& error) {
    report.Say(Tr(L"Closing Bruma..."), 15);
    CloseBruma(dir);
    report.Say(Tr(L"Removing Bruma..."), 50);
    if (!options.noSystem) UnregisterSystem();
    bruma::platform::DisableDialogHook(Combine(dir, L"BrumaDialog.dll")); // never leave the system pointing at a deleted dll
    bruma::platform::RemoveStaleDialogHook();                             // also when the path differs (8.3 names, another --dir)
    bool ok = true;
    for (const wchar_t* name : kPayload) {
        const std::wstring path = Combine(dir, name);
        DeleteFileW((path + L".old").c_str());
        if (_wcsicmp(name, L"BrumaSetup.exe") == 0) continue; // this exe: removed once it has ended
        if (_wcsicmp(name, L"BrumaDialog.dll") == 0) { // a program that opened a dialog still has it loaded: it goes with the folder later
            DeleteFileW(path.c_str());
            continue;
        }
        if (Exists(path) && !DeleteFileW(path.c_str())) {
            error = Format(Tr(L"Could not remove {0}."), {name});
            ok = false;
        }
    }
    if (ok) {
        // The setup that is running cannot delete itself: a hidden shell does it a moment after
        // this process ends, and takes the folder with it when nothing else is left.
        const std::wstring setup = Combine(dir, L"BrumaSetup.exe");
        wchar_t system[MAX_PATH];
        GetSystemDirectoryW(system, MAX_PATH);
        std::wstring command = std::wstring(L"\"") + system + L"\\cmd.exe\" /c ping -n 3 127.0.0.1 >nul & del /f /q \"" + setup +
                               L"\" & rmdir \"" + dir + L"\"";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION info{};
        if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, nullptr,
                           &startup, &info)) {
            CloseHandle(info.hThread);
            CloseHandle(info.hProcess);
        }
        report.Say(Tr(L"Bruma was removed. Your settings were kept."), 100);
    }
    return ok;
}

// ---------------------------------------------------------------- command line and window

bool ParseArguments(Options& options) {
    int count = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!argv) return false;
    bool ok = true;
    bool dirGiven = false; // "--dir" with an empty value is an error, not "use the default"
    for (int i = 1; i < count && ok; ++i) {
        const std::wstring arg = argv[i];
        const auto value = [&](std::wstring& out) {
            if (i + 1 >= count) return false;
            out = argv[++i];
            return true;
        };
        std::wstring text;
        if (arg == L"--update") options.mode = Mode::Update;
        else if (arg == L"--uninstall") options.mode = Mode::Uninstall;
        else if (arg == L"--dialogs-on") options.mode = Mode::DialogsOn;
        else if (arg == L"--dialogs-off") options.mode = Mode::DialogsOff;
        else if (arg == L"--silent") options.silent = true;
        else if (arg == L"--no-system") options.noSystem = true;
        else if (arg == L"--no-launch") options.noLaunch = true;
        else if (arg == L"--no-autostart") options.autostart = false;
        else if (arg == L"--no-explorer") options.useExplorer = false;
        else if (arg == L"--force") options.force = true;
        else if (arg == L"--dir") {
            ok = value(options.dir);
            dirGiven = true;
        }
        else if (arg == L"--source") ok = value(options.source);
        else if (arg == L"--zip") ok = value(options.zip);
        else if (arg == L"--preview") ok = value(options.preview);
        else if (arg == L"--sha256") {
            ok = value(text);
            options.sha256 = Narrow(text);
        } else ok = false;
    }
    LocalFree(argv);
    if (!options.zip.empty() && options.sha256.empty()) ok = false; // a zip is never trusted without its digest
    // A folder is an absolute path with a drive or a share and no trailing backslash; anything else
    // (empty, relative, a drive root) would make the process match and the copy go somewhere unclear.
    for (std::wstring* path : {&options.dir, &options.source}) {
        if (path->empty() && (path != &options.dir || !dirGiven)) continue;
        while (path->size() > 3 && (path->back() == L'\\' || path->back() == L'/')) path->pop_back();
        const bool drive = path->size() > 3 && std::iswalpha((*path)[0]) && (*path)[1] == L':' && (*path)[2] == L'\\';
        if (!drive && path->rfind(L"\\\\", 0) != 0) ok = false;
    }
    return ok;
}

struct Ui {
    HWND window = nullptr;
    HWND label = nullptr;
    HWND bar = nullptr;
    HWND close = nullptr;
};
Ui gUi;
constexpr UINT kWmProgress = WM_APP + 1;
constexpr UINT kWmDone = WM_APP + 2;

void ShowProgress(const std::wstring& text, int percent) {
    if (!gUi.window) return;
    auto* copy = new std::wstring(text);
    PostMessageW(gUi.window, kWmProgress, static_cast<WPARAM>(percent), reinterpret_cast<LPARAM>(copy));
}

LRESULT CALLBACK SetupProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case kWmProgress: {
        std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lParam));
        SetWindowTextW(gUi.label, text->c_str());
        SendMessageW(gUi.bar, PBM_SETPOS, wParam, 0);
        return 0;
    }
    case kWmDone: { // wParam: success; lParam: an error text, or null
        std::unique_ptr<std::wstring> error(reinterpret_cast<std::wstring*>(lParam));
        if (!wParam && error) SetWindowTextW(gUi.label, error->c_str());
        if (!wParam) SendMessageW(gUi.bar, PBM_SETPOS, 0, 0);
        EnableWindow(gUi.close, TRUE);
        SetFocus(gUi.close);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
            if (IsWindowEnabled(gUi.close)) DestroyWindow(window);
        }
        return 0;
    case WM_CLOSE:
        if (IsWindowEnabled(gUi.close)) DestroyWindow(window); // not while the files are being replaced
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

HWND CreateSetupWindow(HINSTANCE instance, const wchar_t* title) {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);

    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = SetupProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    windowClass.lpszClassName = L"BrumaSetup";
    RegisterClassW(&windowClass);

    const int width = 440;
    const int height = 190;
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    HWND window = CreateWindowExW(0, L"BrumaSetup", title, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                                  area.left + (area.right - area.left - width) / 2, area.top + (area.bottom - area.top - height) / 2,
                                  width, height, nullptr, nullptr, instance, nullptr);
    gUi.window = window;
    HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    gUi.label = CreateWindowW(L"STATIC", Tr(L"Starting..."), WS_CHILD | WS_VISIBLE, 24, 24, width - 64, 40, window, nullptr, instance, nullptr);
    gUi.bar = CreateWindowW(PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE, 24, 76, width - 64, 18, window, nullptr, instance, nullptr);
    gUi.close = CreateWindowW(L"BUTTON", Tr(L"Close"), WS_CHILD | WS_VISIBLE | WS_DISABLED | BS_DEFPUSHBUTTON, width - 120, 112, 80, 28, window,
                              reinterpret_cast<HMENU>(IDOK), instance, nullptr);
    for (HWND child : {gUi.label, gUi.close}) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(gUi.bar, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
    return window;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    {
        bruma::platform::SettingsStore settings; // the language the user picked in Bruma, else Windows'
        settings.Load();
        bruma::platform::ApplyLanguage(settings.Text("language"));
    }
    Options options;
    if (!ParseArguments(options)) {
        if (options.silent) return 2; // a silent run never waits for anyone
        MessageBoxW(nullptr, Tr(L"Usage: BrumaSetup.exe [--update | --uninstall] [--silent] [--dir <folder>] [--no-system] [--no-launch] [--no-autostart] [--no-explorer]"),
                    Tr(L"Bruma Setup"), MB_OK | MB_ICONINFORMATION);
        return 2;
    }
    const std::wstring dir = options.dir.empty() ? DefaultDir() : options.dir;
    if (options.mode == Mode::DialogsOn || options.mode == Mode::DialogsOff) {
        const std::wstring dll = Combine(dir, L"BrumaDialog.dll");
        if (options.mode == Mode::DialogsOff) return bruma::platform::DisableDialogHook(dll) ? 0 : 1;
        // The list of programs: only a first run writes it, so a list the user edited stays.
        bruma::platform::EnsureDialogProgramList();
        return bruma::platform::EnableDialogHook(dll) ? 0 : 1;
    }
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (!options.preview.empty()) {
        const bool drawn = bruma::setup::RenderPreview(options.preview);
        if (SUCCEEDED(com)) CoUninitialize();
        return drawn ? 0 : 1;
    }

    // An install from the folder this exe sits in, or from the package appended to it (the single-file
    // installer); an update from the installed copy has no payload beside it, and an uninstall needs none.
    std::wstring source = options.source.empty() ? ExeFolder() : options.source;
    std::wstring embeddedWork;
    if (options.mode == Mode::Install && options.source.empty()) {
        embeddedWork = TempWork();
        const std::wstring zip = embeddedWork.empty() ? std::wstring() : Combine(embeddedWork, L"payload.zip");
        const std::wstring files = Combine(embeddedWork, L"files");
        if (!zip.empty() && SaveEmbeddedZip(zip) && bruma::core::EnsureDirectory(files) && bruma::platform::ExtractZip(zip, files)) source = files;
    }
    const std::wstring title = Tr(L"Bruma Setup");

    if (!options.silent) {
        const wchar_t* question = nullptr;
        std::wstring text;
        if (options.mode == Mode::Install) {
            text = Format(Tr(L"Install Bruma {0} for the current user?\n\n{1}"), {ReadVersionFile(source), dir});
            question = text.c_str();
        } else if (options.mode == Mode::Uninstall) {
            question = Tr(L"Remove Bruma from this computer? Your settings are kept.");
        }
        if (question && MessageBoxW(nullptr, question, title.c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES) return 3;
    }

    std::atomic<bool> succeeded{false};
    std::wstring error;
    const auto job = [&] {
        Report report;
        report.sink = options.silent ? nullptr : ShowProgress;
        // The shortcut needs a COM apartment on the thread that writes it.
        const HRESULT workerCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        bool ok = false;
        switch (options.mode) {
        case Mode::Install: ok = DoInstall(options, dir, source, report, error); break;
        case Mode::Update: ok = DoUpdate(options, dir, report, error); break;
        case Mode::Uninstall: ok = DoUninstall(options, dir, report, error); break;
        }
        if (!ok) bruma::core::Log(L"setup: failed: %ls", error.c_str());
        succeeded = ok;
        if (SUCCEEDED(workerCom)) CoUninitialize();
        if (gUi.window) PostMessageW(gUi.window, kWmDone, ok ? 1 : 0, ok ? 0 : reinterpret_cast<LPARAM>(new std::wstring(error)));
    };

    if (options.silent) {
        job();
    } else {
        CreateSetupWindow(instance, title.c_str());
        ShowWindow(gUi.window, SW_SHOW);
        std::thread worker(job);
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(gUi.window, &message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
        worker.join();
    }
    RemoveTree(embeddedWork);
    if (SUCCEEDED(com)) CoUninitialize();
    return succeeded ? 0 : 1;
}

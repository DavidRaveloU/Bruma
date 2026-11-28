#include "platform/foreground_app.h"

#include <algorithm>
#include <cwctype>
#include <vector>

#include "core/i18n.h"
#include "core/names.h"

namespace bruma::platform {

using core::i18n::Tr;

namespace {

// Windows' own shell surfaces (Start, search, the text input panel...) are all
// separate hosts with names nobody calls them by.
bool IsShellHost(std::wstring stem) {
    for (wchar_t& c : stem) c = static_cast<wchar_t>(std::towlower(c));
    static const wchar_t* const kHosts[] = {L"shellexperiencehost", L"startmenuexperiencehost",
                                            L"searchhost",          L"searchapp",
                                            L"textinputhost",       L"lockapp"};
    return std::any_of(std::begin(kHosts), std::end(kHosts),
                       [&](const wchar_t* host) { return stem == host; });
}

std::wstring ClassOf(HWND window) {
    wchar_t name[128] = {};
    GetClassNameW(window, name, 128);
    return name;
}

std::wstring PathOf(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t path[MAX_PATH] = {};
    DWORD length = MAX_PATH;
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &length) != FALSE;
    CloseHandle(process);
    return ok ? std::wstring(path, length) : std::wstring();
}

std::wstring StemOf(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring file = slash == std::wstring::npos ? path : path.substr(slash + 1);
    const size_t dot = file.find_last_of(L'.');
    if (dot != std::wstring::npos) file.resize(dot);
    return file;
}

// One string out of the executable's version resource, in its first language.
std::wstring VersionString(const std::vector<BYTE>& data, const wchar_t* name) {
    struct Translation {
        WORD language;
        WORD codePage;
    };
    Translation* translations = nullptr;
    UINT size = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation",
                        reinterpret_cast<LPVOID*>(&translations), &size) ||
        size < sizeof(Translation)) {
        return {};
    }
    wchar_t query[96];
    swprintf_s(query, L"\\StringFileInfo\\%04x%04x\\%ls", translations[0].language,
               translations[0].codePage, name);
    wchar_t* value = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), query, reinterpret_cast<LPVOID*>(&value), &length) || !value) {
        return {};
    }
    return value;
}

} // namespace

std::wstring ForegroundApp::NameFor(const std::wstring& exePath) {
    const auto cached = byPath_.find(exePath);
    if (cached != byPath_.end()) return cached->second;

    const std::wstring stem = StemOf(exePath);
    std::wstring name;
    if (IsShellHost(stem)) {
        name = L"Windows";
    } else {
        std::wstring product, description;
        const DWORD size = GetFileVersionInfoSizeW(exePath.c_str(), nullptr);
        if (size > 0) {
            std::vector<BYTE> data(size);
            if (GetFileVersionInfoW(exePath.c_str(), 0, size, data.data())) {
                product = VersionString(data, L"ProductName");
                description = VersionString(data, L"FileDescription");
            }
        }
        name = core::PickAppName(product, description, stem);
    }
    byPath_[exePath] = name;
    return name;
}

bool ForegroundApp::Poll() {
    HWND window = GetForegroundWindow();
    if (!window) return false;

    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    // Bruma's own windows (its panels, the bar) take the focus when used; the app
    // behind them is still the one the bar should name.
    if (pid == ownPid_) return false;

    const std::wstring windowClass = ClassOf(window);
    std::wstring next;
    HWND target = window;
    if (windowClass == L"Progman" || windowClass == L"WorkerW") {
        next = Tr(L"Desktop");
        target = nullptr;
    } else if (windowClass == L"Shell_TrayWnd" || windowClass == L"Shell_SecondaryTrayWnd") {
        return false;
    } else {
        // A Store app lives in ApplicationFrameHost; the real process owns the
        // CoreWindow inside it.
        if (windowClass == L"ApplicationFrameWindow") {
            if (HWND core = FindWindowExW(window, nullptr, L"Windows.UI.Core.CoreWindow", nullptr)) {
                GetWindowThreadProcessId(core, &pid);
            }
        }
        const std::wstring path = PathOf(pid);
        if (!path.empty()) {
            next = NameFor(path);
            // Start, search and the like have a name but no window worth a menu.
            if (IsShellHost(StemOf(path))) target = nullptr;
        }
        if (next.empty()) {
            wchar_t title[128] = {};
            GetWindowTextW(window, title, 128);
            next = title;
        }
    }

    window_ = target;
    if (next == name_) return false;
    name_ = next;
    return true;
}

} // namespace bruma::platform

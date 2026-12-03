#include "ui/primitives.h"
#include "shell/explorer.h"

#include <d2d1_3.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <cwctype>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "core/explorer_choose.h"
#include "core/explorer_commands.h"
#include "core/explorer_pins.h"
#include "core/explorer_session.h"
#include "core/explorer_tabs.h"
#include "core/file_plan.h"
#include "core/fs_list.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/nav_history.h"
#include "core/paths.h"
#include "core/selection.h"
#include "core/text_edit.h"
#include "core/undo_stack.h"
#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/file_clipboard.h"
#include "platform/file_drag.h"
#include "platform/file_icons.h"
#include "platform/shell_window.h"
#include "platform/file_ops.h"
#include "platform/focus.h"
#include "platform/folder_handoff.h"
#include "platform/fs_enumerate.h"
#include "platform/fs_watch.h"
#include "platform/known_folders.h"
#include "platform/recycle_bin.h"
#include "platform/shell_menu.h"
#include "platform/display.h"
#include "shell/popup_menu.h"
#include "shell/tooltip.h"
#include "ui/explorer_layout.h"
#include "ui/list_layout.h"
#include "ui/theme.h"

namespace bruma::shell {
using core::i18n::Tr;
using core::i18n::TrN;
using core::i18n::Format;

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;
using core::ExplorerCommand;

namespace {

constexpr wchar_t kMessageClass[] = L"BrumaExplorerMessage";
constexpr wchar_t kWindowClass[] = L"BrumaExplorerWindow";
constexpr UINT kWmOpen = WM_APP + 1;    // lParam: new std::wstring*
constexpr UINT kWmListed = WM_APP + 2;  // lParam: new Listed*
constexpr UINT kWmChanged = WM_APP + 3; // wParam: window id (the folder changed on disk)
constexpr UINT kWmIcons = WM_APP + 4;   // icons or thumbnails arrived: repaint
constexpr UINT kWmDrop = WM_APP + 6;    // lParam: new DropJob* (files dropped on a window)
constexpr UINT kWmDrives = WM_APP + 5;  // lParam: std::vector<platform::Drive>* the sidebar lists
constexpr UINT_PTR kViewTimer = 1;  // the pointer rested on the view button
constexpr UINT_PTR kOwnerTimer = 2; // a choose window checks its program is still there
constexpr UINT kWmChoose = WM_APP + 8;  // lParam: new ChooseJob*
constexpr UINT kWmTask = WM_APP + 7;    // lParam: new std::function<void()>* (a background operation finished: run its last step here)
constexpr float kIconDip = 16.0f;
// The three icon sizes: cell, and the picture inside it.
struct GridSpec {
    float cellW, cellH, thumb;
};
GridSpec SpecFor(core::ViewMode mode) {
    switch (mode) {
    case core::ViewMode::GridLarge: return {140.0f, 152.0f, 108.0f};
    case core::ViewMode::GridXL: return {210.0f, 222.0f, 176.0f};
    default: return {96.0f, 98.0f, 60.0f};
    }
}

constexpr float kRowDip = 22.0f;
constexpr float kGutterDip = 28.0f; // blank strip right of the Size column in the details list: right-clicking it opens the folder menu
constexpr float kSideRowDip = 24.0f;
constexpr float kSideHeaderDip = 22.0f;
constexpr float kRadius = 8.0f;
constexpr float kPillRadius = 13.0f;

enum class Focus { List, Address, Filter, Rename, Name };

struct Listed {
    unsigned window = 0;
    unsigned generation = 0;
    platform::DirListing listing;
};

struct SideItem {
    std::wstring label;
    std::wstring path;
    const wchar_t* glyph = nullptr; // null for a section header
    bool pinned = false;            // a folder the user pinned
    bool fold = false;              // the Pinned header: a click folds or unfolds its folders
    bool hint = false;              // a line of help, not a place
};

std::wstring LeafName(const std::wstring& path) {
    std::wstring p = path;
    while (!p.empty() && p.back() == L'\\') p.pop_back();
    if (p.empty()) return Tr(L"This PC");
    if (p == platform::kRecycleBinView) return Tr(L"Recycle Bin");
    const std::size_t cut = p.find_last_of(L'\\');
    return cut == std::wstring::npos ? p : p.substr(cut + 1);
}

// Hidden files and the ones named with a leading dot show faded, until they are selected.
bool IsFaded(const core::FsEntry& e) { return e.hidden || (!e.name.empty() && e.name[0] == L'.'); }

D2D1_COLOR_F Faded(D2D1_COLOR_F color, bool faded) {
    if (faded) color.a *= 0.5f;
    return color;
}

std::wstring PinsPath() { return core::Join(core::Join(core::RoamingAppData(), L"Bruma"), L"explorer-pins.txt"); }

std::atomic<int> gDefaultView{0}; // core::ViewMode as an int, set from the UI thread
std::atomic<bool> gRestoreSession{true}; // set from the UI thread
std::atomic<bool> gStartAtThisPc{false};
core::ViewMode DefaultView() { return static_cast<core::ViewMode>(gDefaultView.load()); }

std::wstring SessionPath() { return core::Join(core::Join(core::RoamingAppData(), L"Bruma"), L"explorer-session.txt"); }

std::wstring ReadSession(const std::wstring& path = SessionPath()) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    std::string bytes(16 * 1024, '\0'); // a session is a few lines; anything bigger is not ours
    DWORD read = 0;
    const bool ok = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok || read == 0) return {};
    std::wstring out(read, L'\0');
    out.resize(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(read), out.data(), static_cast<int>(read))));
    return out;
}

void WriteSession(const std::wstring& text, const std::wstring& path = SessionPath()) {
    core::EnsureDirectory(core::Join(core::RoamingAppData(), L"Bruma"));
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string bytes(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), n, nullptr, nullptr);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(file);
}

// How the listing is shown is Windows' own setting (Folder Options), so the explorer, the file dialogs and
// Windows Explorer agree. Current user only: HKCU, the values Windows itself writes.
struct ViewPrefs {
    bool hidden = false, extensions = false, system = false;
};

constexpr wchar_t kAdvancedKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced";

DWORD AdvancedValue(const wchar_t* name, DWORD fallback) {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, kAdvancedKey, name, RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS ? value : fallback;
}

// Windows' defaults when a value is missing: hidden files hidden (Hidden 2), extensions hidden, system files hidden.
ViewPrefs LoadViewPrefs() {
    ViewPrefs prefs;
    prefs.hidden = AdvancedValue(L"Hidden", 2) == 1;
    prefs.extensions = AdvancedValue(L"HideFileExt", 1) == 0;
    prefs.system = AdvancedValue(L"ShowSuperHidden", 0) == 1;
    return prefs;
}

void SaveViewPrefs(const ViewPrefs& prefs) {
    const auto set = [](const wchar_t* name, DWORD value) {
        RegSetKeyValueW(HKEY_CURRENT_USER, kAdvancedKey, name, REG_DWORD, &value, sizeof(value));
    };
    set(L"Hidden", prefs.hidden ? 1 : 2);
    set(L"HideFileExt", prefs.extensions ? 0 : 1);
    set(L"ShowSuperHidden", prefs.system ? 1 : 0);
    // What Folder Options does, so an open Windows Explorer picks the change up.
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, reinterpret_cast<LPARAM>(L"ShellState"), SMTO_ABORTIFHUNG, 200, nullptr);
}

std::wstring JoinPath(const std::wstring& folder, const std::wstring& name) {
    if (folder.empty()) return name;
    return folder.back() == L'\\' ? folder + name : folder + L'\\' + name;
}

std::wstring FormatDate(long long ticks) {
    if (ticks <= 0) return L"";
    FILETIME ft{static_cast<DWORD>(ticks & 0xFFFFFFFF), static_cast<DWORD>(ticks >> 32)};
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&ft, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return L"";
    wchar_t text[32];
    swprintf(text, 32, L"%04d-%02d-%02d %02d:%02d", local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute);
    return text;
}

std::wstring TypeName(const core::FsEntry& e) {
    if (e.dir) return Tr(L"Folder");
    std::wstring ext = core::Extension(e.name);
    if (ext.empty()) return Tr(L"File");
    for (wchar_t& c : ext) c = static_cast<wchar_t>(towupper(c));
    return Format(Tr(L"{0} file"), {ext});
}

// The name of a key as the command table spells it, or empty.
std::wstring KeyName(WPARAM vk) {
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::wstring(1, static_cast<wchar_t>(vk));
    if (vk >= VK_F1 && vk <= VK_F12) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    switch (vk) {
    case VK_LEFT: return L"Left";
    case VK_RIGHT: return L"Right";
    case VK_UP: return L"Up";
    case VK_DOWN: return L"Down";
    case VK_HOME: return L"Home";
    case VK_END: return L"End";
    case VK_TAB: return L"Tab";
    case VK_RETURN: return L"Enter";
    case VK_ESCAPE: return L"Esc";
    case VK_DELETE: return L"Delete";
    case VK_OEM_COMMA: return L",";
    default: return L"";
    }
}

std::wstring ClipboardText() {
    std::wstring text;
    if (!OpenClipboard(nullptr)) return text;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(data))) {
            text = p;
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return text;
}

bool Inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

D2D1_COLOR_F Alpha(D2D1_COLOR_F color, float alpha) {
    color.a = alpha;
    return color;
}

} // namespace

struct Explorer::Impl {
    HINSTANCE instance = nullptr;
    std::thread thread;
    std::atomic<DWORD> threadId{0};
    HWND messageWindow = nullptr;

    ComPtr<IDWriteFactory> dwrite;
    gfx::Device device;
    bool deviceReady = false;
    Tooltip tip;
    bool tipReady = false;
    PopupMenu popup;
    bool popupReady = false;
    bool showExtensions = false; // Windows' own Folder Options (ViewPrefs), shared with the file dialogs
    bool showSystem = false;
    ComPtr<IDWriteTextFormat> font, fontBold, fontSmall, fontGrid, iconFont, iconFontSmall;
    platform::FileIcons icons;
    std::atomic<int> tasks{0}; // background operations still running
    std::atomic<bool> iconsPosted{false};
    core::Pins pins; // the folders pinned to every sidebar
    bool pinsFolded = false;
    std::vector<platform::Drive> drives; // read off the UI thread: an offline network drive can take a long time
    std::map<std::uint64_t, ComPtr<ID2D1Bitmap>> bitmaps; // GPU copies of icons, by FileImage::id

    // The choose state of a window: what was asked and where the answer goes.
    struct Chooser {
        core::ChooseRequest request;
        std::shared_ptr<std::promise<std::vector<std::wstring>>> promise;
        std::shared_ptr<int> filterOut; // read by Choose once the promise is set
        std::size_t filter = 0; // the file type filter in use
        core::TextEdit nameEdit;
        std::wstring named;     // the selected file the name field was last filled from
        std::wstring hiddenExt; // Save with extensions hidden: the ".txt" the name field leaves out and the answer gets back
        int focusTries = 0;     // the first seconds: the window asks for the foreground again if the program kept it
        bool done = false;
        ~Chooser() {
            if (!done) promise->set_value({}); // closed any other way: cancelled
        }
    };
    struct ChooseJob {
        core::ChooseRequest request;
        std::shared_ptr<std::promise<std::vector<std::wstring>>> promise;
        std::shared_ptr<int> filterOut;
    };

    struct Win {
        Impl* owner = nullptr;
        unsigned id = 0;
        HWND hwnd = nullptr;
        gfx::Surface surface;
        float dpi = 96.0f;
        core::ExplorerTabs tabs;
        core::Selection sel;
        core::TypeAhead ahead;
        core::TextEdit addressEdit, filterEdit, renameEdit;
        std::wstring renameFrom; // the name being edited while focus is Rename: the row is found by it, so a reload cannot misplace the field
        Focus focus = Focus::List;
        enum class Drag { None, Band, Thumb, Tab, Address } drag = Drag::None;
        float bandX = 0, bandY = 0;  // where the rubber band started, in content coordinates
        float bandNowX = 0, bandNowY = 0;
        float thumbGrab = 0;         // where inside the thumb it was grabbed
        std::size_t dragTab = 0;     // the tab being moved
        std::size_t addressAnchor = 0; // where a mouse selection in the address field started
        std::vector<std::wstring> keepSelected; // names selected before a reload of the same folder
        bool sidebarWanted = true;
        std::vector<SideItem> side;
        std::vector<core::FsEntry> raw, view;
        bool loading = false;
        bool busy = false;             // a file operation is running: input and closing wait
        std::wstring note;             // the last thing an operation said, shown in the status bar until a key or click
        core::UndoStack undo;
        unsigned long error = 0;
        unsigned generation = 0;
        std::shared_ptr<std::atomic<bool>> cancel;
        platform::DirWatcher watcher;
        int hoverRow = -1;
        struct Press {
            bool active = false;
            bool clickOnUp = false; // a plain click on one of several selected rows narrows the selection on release
            int row = -1;
            float x = 0, y = 0;
        } press; // a press on a row that may turn into a drag
        bool dragging = false;     // files are being dragged out of this window
        int dropRow = -1;          // the folder row files are being dragged over
        ULONGLONG dropSince = 0;   // since when the pointer rests on it
        std::wstring dropFolder;   // where the last offer said the files would go
        bool viewHover = false; // the pointer is on the view button: it opens its menu after a short rest
        int captionHover = 0;  // 1 minimize, 2 maximize, 3 close: the window buttons are drawn here, not by the system
        bool tracking = false;
        std::unique_ptr<Chooser> choose; // set in the choose state
        platform::ShellWindowEntry shellEntry; // a browser's "Show in folder" waits for Explorer windows; see the header

        explicit Win(std::wstring start) : tabs(std::move(start)) {}
    };
    std::vector<std::unique_ptr<Win>> windows;
    unsigned nextId = 1;

    // ================================================================ thread
    void Run(std::atomic<bool>& ready) {
        const HRESULT com = OleInitialize(nullptr); // drag and drop needs OLE, not just COM
        // The menus Windows draws (the shell's context menu) follow the dark window. shortcut: these two
        // uxtheme ordinals are undocumented (Windows 10 1903+), so they are looked up and skipped if absent.
        if (HMODULE theme = LoadLibraryW(L"uxtheme.dll")) {
            using SetPreferredAppMode = int(WINAPI*)(int);
            using FlushMenuThemes = void(WINAPI*)();
            if (auto setMode = reinterpret_cast<SetPreferredAppMode>(GetProcAddress(theme, MAKEINTRESOURCEA(135)))) setMode(2 /* ForceDark */);
            if (auto flush = reinterpret_cast<FlushMenuThemes>(GetProcAddress(theme, MAKEINTRESOURCEA(136)))) flush();
        }
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()));
        const auto registerClass = [&](const wchar_t* name, WNDPROC proc, UINT style) {
            WNDCLASSEXW windowClass{};
            windowClass.cbSize = sizeof(windowClass);
            windowClass.style = style;
            windowClass.lpfnWndProc = proc;
            windowClass.hInstance = instance;
            windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            windowClass.lpszClassName = name;
            if (name == kWindowClass) { // the Files icon (resource 2; resource 1 is Bruma's own), shown by Alt+Tab and the taskbar
                windowClass.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(2), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                                                  GetSystemMetrics(SM_CYICON), LR_SHARED));
                windowClass.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(2), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                                                    GetSystemMetrics(SM_CYSMICON), LR_SHARED));
            }
            RegisterClassExW(&windowClass);
        };
        registerClass(kMessageClass, MessageProc, 0);
        registerClass(kWindowClass, WindowProc, CS_DBLCLKS);
        messageWindow = CreateWindowExW(0, kMessageClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);
        icons.Start([this] {
            if (!iconsPosted.exchange(true)) PostMessageW(messageWindow, kWmIcons, 0, 0);
        });
        std::thread([notify = messageWindow] {
            auto found = std::make_unique<std::vector<platform::Drive>>(platform::Drives());
            if (PostMessageW(notify, kWmDrives, 0, reinterpret_cast<LPARAM>(found.get()))) found.release();
        }).detach(); // detached on purpose: if Bruma exits first, the post just fails
        threadId = GetCurrentThreadId();
        ready = true;

        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        // An operation that is still running finishes first: leaving it half done would lose data.
        for (int waited = 0; tasks.load() > 0 && waited < 600; ++waited) Sleep(100);
        std::vector<HWND> open;
        for (const auto& w : windows) open.push_back(w->hwnd);
        for (HWND h : open) DestroyWindow(h);
        windows.clear();
        icons.Stop();
        bitmaps.clear();
        if (messageWindow) DestroyWindow(messageWindow);
        font.Reset();
        fontBold.Reset();
        fontSmall.Reset();
        fontGrid.Reset();
        iconFont.Reset();
        iconFontSmall.Reset();
        dwrite.Reset();
        if (SUCCEEDED(com)) OleUninitialize();
    }

    static LRESULT CALLBACK MessageProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) {
            auto* self = static_cast<Impl*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self && message == kWmOpen) {
            std::unique_ptr<std::wstring> path(reinterpret_cast<std::wstring*>(lParam));
            if (wParam == 1) { // reveal: bring a window already on this folder to the front instead of opening another
                for (auto& w : self->windows) {
                    if (_wcsicmp(self->Path(*w).c_str(), path->c_str()) != 0) continue;
                    if (IsIconic(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
                    SetForegroundWindow(w->hwnd);
                    return 0;
                }
            }
            const std::size_t split = path->find(L'\n'); // "folder", a new line, "name to select"
            self->OpenWindow(path->substr(0, split), nullptr, split == std::wstring::npos ? L"" : path->substr(split + 1));
            return 0;
        }
        if (self && message == kWmChoose) {
            std::unique_ptr<ChooseJob> job(reinterpret_cast<ChooseJob*>(lParam));
            auto chooser = std::make_unique<Chooser>();
            chooser->request = job->request;
            chooser->promise = job->promise;
            chooser->filterOut = job->filterOut;
            self->OpenWindow(job->request.startDir, std::move(chooser));
            return 0;
        }
        if (self && message == kWmListed) {
            std::unique_ptr<Listed> listed(reinterpret_cast<Listed*>(lParam));
            self->OnListed(*listed);
            return 0;
        }
        if (self && message == kWmDrives) {
            std::unique_ptr<std::vector<platform::Drive>> found(reinterpret_cast<std::vector<platform::Drive>*>(lParam));
            self->drives = std::move(*found);
            for (auto& w : self->windows) {
                self->BuildSidebar(*w);
                self->Paint(*w);
            }
            return 0;
        }
        if (self && message == kWmIcons) {
            self->iconsPosted = false;
            for (auto& w : self->windows) self->Paint(*w);
            return 0;
        }
        if (self && message == kWmTask) {
            std::unique_ptr<std::function<void()>> step(reinterpret_cast<std::function<void()>*>(lParam));
            (*step)();
            return 0;
        }
        if (self && message == kWmChanged) {
            if (Win* w = self->Find(static_cast<unsigned>(wParam))) self->Reload(*w, true);
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    Win* Find(unsigned id) {
        for (auto& w : windows) {
            if (w->id == id) return w.get();
        }
        return nullptr;
    }

    // ================================================================ windows
    void OpenWindow(const std::wstring& requested, std::unique_ptr<Chooser> choose = nullptr, const std::wstring& select = L"") {
        if (!deviceReady) deviceReady = device.Create();
        if (deviceReady && !tipReady) tipReady = tip.Create(device, instance);
        if (deviceReady && !popupReady) popupReady = popup.Create(instance, device, true);
        if (!deviceReady) {
            core::Log(L"explorer: no graphics device");
            return;
        }
        if (!font && !CreateFonts()) return;

        // A fresh start opens where the settings say; "This PC" is the empty path, and asking for it by name opens it.
        std::wstring start = requested == platform::kThisPcView ? std::wstring()
                             : !requested.empty()               ? requested
                             : !gRestoreSession && gStartAtThisPc ? std::wstring()
                                                                  : platform::HomeFolder();
        const bool first = windows.empty();
        auto win = std::make_unique<Win>(start);
        if (choose) win->choose = std::move(choose);
        bool restored = false;
        if (first && requested.empty() && !win->choose && gRestoreSession) {
            const core::SessionState saved = core::ParseSession(ReadSession());
            if (!saved.tabs.empty()) {
                win->tabs = core::RestoreSession(saved, start);
                restored = true;
            }
        }
        win->tabs.SetOpenView(DefaultView());
        if (!restored && !win->choose) win->tabs.Active().view = DefaultView(); // a restored session keeps its own views
        const ViewPrefs prefs = LoadViewPrefs();
        showExtensions = prefs.extensions;
        showSystem = prefs.system;
        for (std::size_t t = 0; t < win->tabs.Count(); ++t) win->tabs.At(t).showHidden = prefs.hidden; // the setting is global
        win->owner = this;
        win->id = nextId++;
        LoadPins();
        BuildSidebar(*win);
        Win* raw = win.get();
        windows.push_back(std::move(win));

        const float scale = static_cast<float>(GetDpiForSystem()) / 96.0f;
        const int offset = raw->choose ? 0 : static_cast<int>((windows.size() - 1) % 8) * 28;
        const int width = static_cast<int>((raw->choose ? 920 : 1100) * scale), height = static_cast<int>((raw->choose ? 580 : 700) * scale);
        // Our own frame: no system title bar, resizable by its edges, and no redirection bitmap, so the
        // only thing on screen is what we compose (a resize can no longer show an unpainted area).
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const int x = work.left + std::max(0, (static_cast<int>(work.right - work.left) - width) / 2) + offset;
        const int y = work.top + std::max(0, (static_cast<int>(work.bottom - work.top) - height) / 2) + offset;
        HWND hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, kWindowClass, Tr(L"Files"),
                                    WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU,
                                    x, y, width, height, nullptr, nullptr, instance, raw);
        if (!hwnd) {
            core::Log(L"explorer: the window could not be created");
            windows.pop_back();
            return;
        }
        if (offset > 0) {
            RECT r{};
            GetWindowRect(hwnd, &r);
            SetWindowPos(hwnd, nullptr, r.left + offset, r.top + offset, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        const BOOL dark = th::IsLight() ? FALSE : TRUE;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        const int round = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
        raw->dpi = static_cast<float>(GetDpiForWindow(hwnd));
        {
            platform::DropCallbacks drop;
            const unsigned id = raw->id;
            drop.over = [this, id](const std::vector<std::wstring>& p, platform::DropPoint at, unsigned long keys, unsigned long allowed) {
                return OnDropOver(id, p, at, keys, allowed);
            };
            drop.drop = [this, id](const std::vector<std::wstring>& p, platform::DropPoint at, unsigned long, unsigned long effect) {
                OnDropped(id, p, at, effect);
            };
            drop.leave = [this, id] { OnDropLeave(id); };
            platform::RegisterFileDrop(hwnd, std::move(drop));
        }
        if (raw->choose) PrepareChooser(*raw);
        else Tab(*raw).focusName = select;
        if (!raw->choose) {
            raw->shellEntry.Register(raw->hwnd);
            raw->shellEntry.Navigate(Path(*raw)); // listed before the folder is read: the caller that asked for it is already waiting
        }
        ShowWindow(hwnd, SW_SHOW);
        platform::BringToFront(hwnd);
        // The first window of a session can be the active one and still sit one window behind (seen
        // with a window of another app in front of it), so the z-order is set explicitly.
        SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        Reload(*raw, false);
    }

    // ---------------------------------------------------------------- pinned folders
    // Read again whenever a window opens or a pin changes, so a file dialog and the explorer, which are separate
    // programs, see each other's pins.
    static bool IsFolder(const std::wstring& path) {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }

    void LoadPins() { pins = core::ParsePins(ReadSession(PinsPath())); }

    void ChangePins(const std::function<void(core::Pins&)>& change) {
        LoadPins(); // another program may have changed them since
        change(pins);
        WriteSession(core::SerializePins(pins), PinsPath());
        for (auto& win : windows) {
            BuildSidebar(*win);
            Paint(*win);
        }
    }

    void PinFolders(const std::vector<std::wstring>& folders, std::size_t at) {
        std::vector<std::wstring> dirs;
        for (const std::wstring& f : folders) {
            if (IsFolder(f)) dirs.push_back(f);
        }
        if (!dirs.empty()) ChangePins([&](core::Pins& list) { core::PinAt(list, dirs, at); });
    }

    void TogglePinned(const std::wstring& folder) {
        ChangePins([&](core::Pins& list) { core::TogglePin(list, folder); });
    }

    // Pins follow a folder that was renamed or moved, as Windows' Quick Access does.
    void FollowPins(const std::wstring& from, const std::wstring& to) {
        LoadPins();
        if (!core::FollowMoved(pins, from, to)) return;
        ChangePins([](core::Pins&) {});
    }

    void BuildSidebar(Win& w) {
        w.side.clear();
        // Always there, so there is a place to drop a folder; it says so while it is empty.
        SideItem header{Tr(L"Pinned"), L"", nullptr};
        header.fold = true;
        w.side.push_back(std::move(header));
        if (!pinsFolded) {
            if (pins.empty()) {
                SideItem hint{Tr(L"Drop folders here"), L"", nullptr};
                hint.hint = true;
                w.side.push_back(std::move(hint));
            }
            for (const std::wstring& pin : pins) {
                SideItem item{LeafName(pin), pin, L""};
                item.pinned = true;
                w.side.push_back(std::move(item));
            }
        }
        w.side.push_back({Tr(L"Places"), L"", nullptr});
        w.side.push_back({Tr(L"Home"), platform::HomeFolder(), L""});
        for (const platform::Place& p : platform::KnownFolders()) {
            const wchar_t* glyph = L"";
            if (p.label == L"Desktop") glyph = L"";
            else if (p.label == L"Documents") glyph = L"";
            else if (p.label == L"Downloads") glyph = L"";
            else if (p.label == L"Music") glyph = L"";
            else if (p.label == L"Pictures") glyph = L"";
            else if (p.label == L"Videos") glyph = L"";
            w.side.push_back({Tr(p.label.c_str()), p.path, glyph});
        }
        w.side.push_back({Tr(L"Recycle Bin"), platform::kRecycleBinView, L""});
        w.side.push_back({Tr(L"This PC"), L"", nullptr});
        for (const platform::Drive& d : drives) {
            std::wstring label = d.root.substr(0, 2);
            if (!d.label.empty()) label += L"  " + d.label;
            w.side.push_back({label, d.root, L""});
        }
    }

    bool CreateFonts() {
        const auto make = [&](const wchar_t* family, float dip, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& out) {
            if (FAILED(dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                dip, L"en-us", out.GetAddressOf()))) {
                return;
            }
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        };
        make(th::UiFont, 12.5f, DWRITE_FONT_WEIGHT_NORMAL, font);
        make(th::UiFont, 12.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, fontBold);
        make(th::UiFont, 11.5f, DWRITE_FONT_WEIGHT_NORMAL, fontSmall);
        make(th::UiFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, fontGrid);
        if (fontGrid) {
            fontGrid->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            fontGrid->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
            fontGrid->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        }
        make(th::IconFont, 14.0f, DWRITE_FONT_WEIGHT_NORMAL, iconFont);
        make(th::IconFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, iconFontSmall);
        if (!(font && fontBold && fontSmall && fontGrid && iconFont && iconFontSmall)) {
            core::Log(L"explorer: fonts could not be created");
            return false;
        }
        return true;
    }

    void DestroyWin(HWND hwnd) {
        for (auto it = windows.begin(); it != windows.end(); ++it) {
            if ((*it)->hwnd != hwnd) continue;
            Win& w = **it;
            if (!w.choose) WriteSession(core::SerializeSession(core::CaptureSession(w.tabs)));
            w.watcher.Stop();
            if (w.cancel) w.cancel->store(true);
            if (deviceReady) w.surface.Detach(device);
            windows.erase(it);
            return;
        }
    }

    // ================================================================ loading
    core::ExplorerTab& Tab(Win& w) { return w.tabs.Active(); }
    const std::wstring& Path(Win& w) { return Tab(w).history.Current(); }

    // Starts reading the active tab's folder. `keepFocus` remembers the entry under the focus so
    // the selection survives a reload.
    void Reload(Win& w, bool keepFocus) {
        core::ExplorerTab& tab = Tab(w);
        if (keepFocus && w.sel.Focus() >= 0 && static_cast<std::size_t>(w.sel.Focus()) < w.view.size()) {
            tab.focusName = w.view[static_cast<std::size_t>(w.sel.Focus())].name;
        }
        w.keepSelected.clear();
        if (keepFocus) {
            for (std::size_t row : w.sel.Rows()) {
                if (row < w.view.size()) w.keepSelected.push_back(w.view[row].name);
            }
        } else { // another folder: the old rows must not stay clickable under the new path
            w.raw.clear();
            w.view.clear();
            w.sel.Reset(0);
        }
        icons.Cancel();
        if (!iconsPosted.exchange(true)) PostMessageW(messageWindow, kWmIcons, 0, 0); // other windows lost their queue: repaint asks again
        if (w.cancel) w.cancel->store(true);
        w.cancel = std::make_shared<std::atomic<bool>>(false);
        ++w.generation;
        w.loading = true;
        w.error = 0;

        const std::wstring path = Path(w);
        SetWindowTextW(w.hwnd, Format(Tr(L"{0} - Files"), {LeafName(path)}).c_str());
        w.watcher.Stop();
        const unsigned id = w.id;
        const HWND notify = messageWindow;
        if (!path.empty() && path != platform::kRecycleBinView) w.watcher.Watch(path, [id, notify] { PostMessageW(notify, kWmChanged, id, 0); });

        const unsigned generation = w.generation;
        const auto cancel = w.cancel;
        std::thread([id, generation, notify, path, cancel] {
            auto listed = std::make_unique<Listed>();
            listed->window = id;
            listed->generation = generation;
            if (path.empty()) { // "This PC": the drives
                listed->listing.ok = true;
                for (const platform::Drive& d : platform::Drives()) {
                    core::FsEntry e;
                    e.name = d.root;
                    e.dir = true;
                    listed->listing.entries.push_back(std::move(e));
                }
            } else if (path == platform::kRecycleBinView) {
                listed->listing.ok = true;
                listed->listing.entries = platform::ListRecycleBin();
            } else {
                listed->listing = platform::ListDirectory(path, cancel.get());
            }
            if (cancel->load()) return;
            if (PostMessageW(notify, kWmListed, 0, reinterpret_cast<LPARAM>(listed.get()))) listed.release();
        }).detach();
        Paint(w);
    }

    void OnListed(Listed& listed) {
        Win* w = Find(listed.window);
        if (!w || listed.generation != w->generation) return;
        w->loading = false;
        w->error = listed.listing.ok ? 0 : listed.listing.error;
        w->raw = std::move(listed.listing.entries);
        if (!w->choose) w->shellEntry.Navigate(Path(*w));
        Rebuild(*w);
        Paint(*w);
    }

    // The name as it is drawn: without the extension when extensions are off (folders keep their dots).
    std::wstring Shown(const core::FsEntry& e) const {
        if (showExtensions || e.dir) return e.name;
        const std::wstring ext = core::Extension(e.name);
        return ext.empty() ? e.name : e.name.substr(0, e.name.size() - ext.size() - 1);
    }

    // In the choose state only what the program asked for is listed: folders always, files that match the
    // file type (none when a folder is asked for).
    bool Offered(Win& w, const core::FsEntry& e) {
        if (!w.choose || e.dir) return true;
        const core::ChooseRequest& r = w.choose->request;
        if (r.kind == core::ChooseKind::Folder) return false;
        return r.filters.empty() || core::MatchesPatterns(e.name, r.filters[w.choose->filter].patterns);
    }

    // Applies hidden-files, filter and sort to the raw listing, then puts the focus back.
    void Rebuild(Win& w) {
        core::ExplorerTab& tab = Tab(w);
        std::vector<core::FsEntry> shown;
        shown.reserve(w.raw.size());
        for (const core::FsEntry& e : w.raw) {
            if ((tab.showHidden || !e.hidden) && (showSystem || !e.system) && Offered(w, e)) shown.push_back(e);
        }
        if (!tab.filter.empty()) {
            std::vector<core::FsEntry> ranked;
            for (const core::FilterHit& hit : core::FilterEntries(shown, tab.filter)) ranked.push_back(shown[hit.index]);
            w.view = std::move(ranked);
        } else {
            core::SortEntries(shown, tab.sort);
            w.view = std::move(shown);
        }
        w.sel.Reset(w.view.size());
        if (!w.keepSelected.empty()) {
            bool first = true;
            for (std::size_t i = 0; i < w.view.size(); ++i) {
                if (std::find(w.keepSelected.begin(), w.keepSelected.end(), w.view[i].name) == w.keepSelected.end()) continue;
                if (first) w.sel.Click(i); else w.sel.Toggle(i);
                first = false;
            }
            w.keepSelected.clear();
        } else if (!tab.focusName.empty()) {
            for (std::size_t i = 0; i < w.view.size(); ++i) {
                if (w.view[i].name == tab.focusName) {
                    w.sel.Click(i);
                    break;
                }
            }
        }
        if (w.sel.Focus() < 0 && !tab.filter.empty() && !w.view.empty()) w.sel.Click(0);
        tab.scroll = ui::ClampScroll(Metrics(w), tab.scroll);
        Reveal(w);
    }

    ui::ExplorerLayout Layout(Win& w) {
        RECT client{};
        GetClientRect(w.hwnd, &client);
        const float scale = w.dpi / 96.0f;
        ui::ExplorerLayout l = ui::ComputeExplorerLayout(client.right / scale, client.bottom / scale, w.sidebarWanted,
                                                         w.choose ? ui::kExplorerFooterHDip : 0.0f);
        if (Tab(w).view == core::ViewMode::Carousel) ui::AddCarouselCovers(l);
        return l;
    }

    ui::ListMetrics Metrics(Win& w) {
        const ui::ExplorerLayout l = Layout(w);
        ui::ListMetrics m;
        m.count = w.view.size();
        m.viewportWidth = l.list.right - l.list.left;
        m.viewportHeight = l.list.bottom - l.list.top;
        m.tail = 2.0f * kRowDip;
        if (core::IsIconView(Tab(w).view)) {
            const GridSpec spec = SpecFor(Tab(w).view);
            m.cellWidth = spec.cellW;
            m.cellHeight = spec.cellH;
            m.columns = ui::ColumnsFor(m.viewportWidth - 12.0f, spec.cellW);
        } else {
            m.cellHeight = kRowDip;
            m.viewportWidth -= kGutterDip; // the strip right of Size belongs to the folder, not to a row
        }
        return m;
    }

    void Reveal(Win& w) {
        if (w.sel.Focus() < 0) return;
        core::ExplorerTab& tab = Tab(w);
        tab.scroll = ui::ScrollToReveal(Metrics(w), static_cast<std::size_t>(w.sel.Focus()), tab.scroll);
    }

    // ================================================================ navigation
    void GoTo(Win& w, const std::wstring& path, const std::wstring& focusName = L"") {
        core::ExplorerTab& tab = Tab(w);
        tab.history.Visit(path);
        tab.focusName = focusName;
        tab.scroll = 0;
        tab.filter.clear();
        w.filterEdit.SetText(L"");
        w.focus = Focus::List;
        Reload(w, false);
    }

    void GoBackOrForward(Win& w, bool back) {
        core::ExplorerTab& tab = Tab(w);
        const std::wstring from = tab.history.Current();
        if (!(back ? tab.history.Back() : tab.history.Forward())) return;
        tab.focusName = back ? LeafName(from) : L"";
        tab.scroll = 0;
        Reload(w, false);
    }

    void GoUp(Win& w) {
        const std::wstring here = Path(w);
        if (here.empty()) return;
        const std::wstring parent = core::ParentPath(here);
        GoTo(w, parent, parent.empty() ? here : LeafName(here));
    }

    void OpenEntry(Win& w, std::size_t row, bool newTab) {
        if (row >= w.view.size()) return;
        const core::FsEntry& e = w.view[row];
        if (InBin(w)) return Note(w, Tr(L"Restore it first (right click, Restore)"));
        if (w.choose && !e.dir) { // a file was picked
            // Enter on a selection of several files takes all of them; a click on a single one selects just it.
            const std::vector<std::size_t> rows = w.sel.Rows();
            const bool inSelection = w.choose->request.kind == core::ChooseKind::OpenMany && rows.size() > 1 &&
                                     std::find(rows.begin(), rows.end(), row) != rows.end();
            if (!inSelection) w.sel.Click(row);
            return ChooseAccept(w);
        }
        const std::wstring target = JoinPath(Path(w), e.name);
        if (e.dir) {
            if (newTab) {
                w.tabs.Open(target);
                SwitchedTab(w);
            } else {
                GoTo(w, target);
            }
        } else {
            ShellExecuteW(w.hwnd, L"open", target.c_str(), nullptr, Path(w).c_str(), SW_SHOWNORMAL);
        }
    }

    void SwitchedTab(Win& w) {
        w.filterEdit.SetText(Tab(w).filter);
        w.focus = Focus::List;
        Reload(w, false);
    }

    void CommitAddress(Win& w) {
        const std::wstring typed = core::ExpandPath(w.addressEdit.Text(), platform::HomeFolder(), platform::Environment);
        w.focus = Focus::List;
        if (typed.empty()) {
            GoTo(w, L"");
            return;
        }
        const DWORD attrs = GetFileAttributesW(typed.c_str());
        if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) {
            GoTo(w, typed);
        } else if (attrs != INVALID_FILE_ATTRIBUTES) {
            ShellExecuteW(w.hwnd, L"open", typed.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else {
            Note(w, Tr(L"That path does not exist")); // the field closes and the folder stays
        }
    }

    void SetSort(Win& w, core::SortKey key) {
        core::SortSpec& sort = Tab(w).sort;
        if (sort.key == key) {
            sort.ascending = !sort.ascending;
        } else {
            sort.key = key;
            sort.ascending = key == core::SortKey::Name || key == core::SortKey::Type; // newest and biggest first
        }
        Reload(w, true);
    }

    void Execute(Win& w, ExplorerCommand command) {
        if (w.choose) { // one folder view: no tabs, no more windows
            switch (command) {
            case ExplorerCommand::NewTab: case ExplorerCommand::DuplicateTab: case ExplorerCommand::CloseTab:
            case ExplorerCommand::ReopenTab: case ExplorerCommand::NewWindow: case ExplorerCommand::OpenInNewTab: return;
            default: break;
            }
        }
        core::ExplorerTab& tab = Tab(w);
        switch (command) {
        case ExplorerCommand::Back: GoBackOrForward(w, true); break;
        case ExplorerCommand::Forward: GoBackOrForward(w, false); break;
        case ExplorerCommand::Up: GoUp(w); break;
        case ExplorerCommand::Refresh: Reload(w, true); break;
        case ExplorerCommand::GoHome: GoTo(w, platform::HomeFolder()); break;
        case ExplorerCommand::Copy: if (w.focus == Focus::List) CopyOrCut(w, false); break;
        case ExplorerCommand::Cut: if (w.focus == Focus::List) CopyOrCut(w, true); break;
        case ExplorerCommand::Paste: if (w.focus == Focus::List) Paste(w); break;
        case ExplorerCommand::Delete: if (w.focus == Focus::List) DeleteSelection(w, false); break;
        case ExplorerCommand::DeletePermanently: if (w.focus == Focus::List) DeleteSelection(w, true); break;
        case ExplorerCommand::NewFolder: if (w.focus == Focus::List) NewItem(w, true); break;
        case ExplorerCommand::NewFile: if (w.focus == Focus::List) NewItem(w, false); break;
        case ExplorerCommand::Undo: if (w.focus == Focus::List) UndoLast(w); break;
        case ExplorerCommand::CopyPath: if (w.focus == Focus::List) CopyPath(w); break;
        case ExplorerCommand::Rename: StartRename(w); break;
        case ExplorerCommand::FocusAddress:
            w.addressEdit.SetText(Path(w));
            w.addressEdit.SelectAll();
            w.focus = Focus::Address;
            Paint(w);
            break;
        case ExplorerCommand::FocusFilter:
            w.focus = Focus::Filter;
            w.filterEdit.SelectAll();
            Paint(w);
            break;
        case ExplorerCommand::ClearFilter:
            if (w.focus == Focus::Rename) {
                w.focus = Focus::List;
            } else if (w.focus == Focus::Address) {
                w.focus = Focus::List;
            } else if (!tab.filter.empty()) {
                tab.filter.clear();
                w.filterEdit.SetText(L"");
                w.focus = Focus::List;
                Rebuild(w);
            } else {
                if (w.choose && w.focus == Focus::List) return void(CloseChooser(w)); // Esc cancels
                w.focus = Focus::List;
            }
            Paint(w);
            break;
        case ExplorerCommand::NewTab:
            w.tabs.Open(Path(w));
            SwitchedTab(w);
            break;
        case ExplorerCommand::DuplicateTab:
            w.tabs.Duplicate();
            SwitchedTab(w);
            break;
        case ExplorerCommand::CloseTab:
            if (w.tabs.Close(w.tabs.ActiveIndex())) SwitchedTab(w);
            else DestroyWindow(w.hwnd); // frees `w`: nothing may touch it afterwards
            break;
        case ExplorerCommand::ReopenTab:
            if (w.tabs.Reopen()) SwitchedTab(w);
            break;
        case ExplorerCommand::NextTab:
            w.tabs.Next();
            SwitchedTab(w);
            break;
        case ExplorerCommand::PreviousTab:
            w.tabs.Previous();
            SwitchedTab(w);
            break;
        case ExplorerCommand::NewWindow:
            PostMessageW(messageWindow, kWmOpen, 0, reinterpret_cast<LPARAM>(new std::wstring(Path(w))));
            break;
        case ExplorerCommand::ToggleHidden:
            tab.showHidden = !tab.showHidden;
            SaveViewPrefs({tab.showHidden, showExtensions, showSystem});
            tab.focusName = w.sel.Focus() >= 0 ? w.view[static_cast<std::size_t>(w.sel.Focus())].name : L"";
            Rebuild(w);
            Paint(w);
            break;
        case ExplorerCommand::ToggleExtensions:
            showExtensions = !showExtensions;
            SaveViewPrefs({tab.showHidden, showExtensions, showSystem});
            if (w.choose && w.choose->request.kind == core::ChooseKind::Save) FillName(w, w.choose->nameEdit.Text() + w.choose->hiddenExt, false);
            Paint(w);
            break;
        case ExplorerCommand::ToggleSystemFiles:
            showSystem = !showSystem;
            SaveViewPrefs({tab.showHidden, showExtensions, showSystem});
            tab.focusName = w.sel.Focus() >= 0 ? w.view[static_cast<std::size_t>(w.sel.Focus())].name : L"";
            Rebuild(w);
            Paint(w);
            break;
        case ExplorerCommand::OpenConsole: {
            const std::wstring here = Path(w);
            if (here.empty() || InBin(w)) break;
            // Windows Terminal when it is installed, the classic console otherwise.
            const std::wstring args = L"-d \"" + here + L"\"";
            const auto launched = reinterpret_cast<INT_PTR>(ShellExecuteW(w.hwnd, L"open", L"wt.exe", args.c_str(), here.c_str(), SW_SHOWNORMAL));
            if (launched <= 32) ShellExecuteW(w.hwnd, L"open", L"cmd.exe", nullptr, here.c_str(), SW_SHOWNORMAL);
            break;
        }
        case ExplorerCommand::OpenInWindowsExplorer: {
            platform::AllowExplorerFor(5000); // on purpose: the hand-over leaves this window alone
            const std::wstring args = InBin(w) ? std::wstring(L"shell:RecycleBinFolder") : L"\"" + Path(w) + L"\"";
            ShellExecuteW(w.hwnd, L"open", L"explorer.exe", Path(w).empty() && !InBin(w) ? nullptr : args.c_str(), nullptr, SW_SHOWNORMAL);
            break;
        }
        case ExplorerCommand::ShowMenu:
            ShowOptionsMenu(w);
            break;
        case ExplorerCommand::ToggleSidebar:
            w.sidebarWanted = !w.sidebarWanted;
            Paint(w);
            break;
        case ExplorerCommand::ViewDetails:
        case ExplorerCommand::ViewGrid:
        case ExplorerCommand::ViewGridLarge:
        case ExplorerCommand::ViewGridXL:
        case ExplorerCommand::ViewCarousel:
            tab.view = command == ExplorerCommand::ViewGrid        ? core::ViewMode::Grid
                       : command == ExplorerCommand::ViewGridLarge ? core::ViewMode::GridLarge
                       : command == ExplorerCommand::ViewGridXL    ? core::ViewMode::GridXL
                       : command == ExplorerCommand::ViewCarousel  ? core::ViewMode::Carousel
                                                                   : core::ViewMode::Details;
            if (tab.view == core::ViewMode::Carousel && w.sel.Focus() >= 0) w.sel.Click(static_cast<std::size_t>(w.sel.Focus())); // one at a time
            tab.scroll = ui::ClampScroll(Metrics(w), tab.scroll);
            Reveal(w);
            Paint(w);
            break;
        case ExplorerCommand::SortByName: SetSort(w, core::SortKey::Name); break;
        case ExplorerCommand::SortByDate: SetSort(w, core::SortKey::Modified); break;
        case ExplorerCommand::SortByType: SetSort(w, core::SortKey::Type); break;
        case ExplorerCommand::SortBySize: SetSort(w, core::SortKey::Size); break;
        case ExplorerCommand::ReverseSort:
            tab.sort.ascending = !tab.sort.ascending;
            Reload(w, true);
            break;
        case ExplorerCommand::SelectAll:
            if (Tab(w).view == core::ViewMode::Carousel) break; // the carousel holds one item at a time
            w.sel.SelectAll();
            Paint(w);
            break;
        case ExplorerCommand::InvertSelection:
            w.sel.Invert();
            Paint(w);
            break;
        case ExplorerCommand::Open:
            if (w.sel.Focus() >= 0) OpenEntry(w, static_cast<std::size_t>(w.sel.Focus()), false);
            else if (w.choose && !w.sel.Rows().empty()) ChooseAccept(w); // Ctrl+A leaves no focused row
            break;
        case ExplorerCommand::OpenInNewTab:
            if (w.sel.Focus() >= 0) OpenEntry(w, static_cast<std::size_t>(w.sel.Focus()), true);
            break;
        default: break;
        }
    }

    // ================================================================ geometry shared by paint and mouse
    struct Chip {
        D2D1_RECT_F rect{};
        D2D1_RECT_F close{};
    };

    std::vector<Chip> TabChips(Win& w, const ui::ExplorerLayout& l) {
        std::vector<Chip> chips;
        const float count = static_cast<float>(w.tabs.Count());
        const float room = (l.tabs.right - l.tabs.left) - 40.0f;
        const float width = std::clamp(room / count - 4.0f, 72.0f, 180.0f);
        float x = l.tabs.left;
        for (std::size_t i = 0; i < w.tabs.Count(); ++i) {
            Chip c;
            c.rect = D2D1::RectF(x, l.tabs.top, x + width, l.tabs.bottom);
            c.close = D2D1::RectF(c.rect.right - 20.0f, c.rect.top + 3.0f, c.rect.right - 3.0f, c.rect.bottom - 3.0f);
            chips.push_back(c);
            x += width + 4.0f;
        }
        return chips;
    }

    D2D1_RECT_F PlusButton(Win& w, const ui::ExplorerLayout& l) {
        const std::vector<Chip> chips = TabChips(w, l);
        const float x = chips.empty() ? l.tabs.left : chips.back().rect.right + 4.0f;
        return D2D1::RectF(x, l.tabs.top + 1.0f, x + 22.0f, l.tabs.bottom - 1.0f);
    }

    struct Crumb {
        D2D1_RECT_F rect;
        std::wstring path;
        std::wstring label;
    };

    float TextWidth(const std::wstring& text, IDWriteTextFormat* format) {
        ComPtr<IDWriteTextLayout> layout;
        dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, 4000.0f, 100.0f, layout.GetAddressOf());
        DWRITE_TEXT_METRICS metrics{};
        if (layout) layout->GetMetrics(&metrics);
        return metrics.widthIncludingTrailingWhitespace;
    }

    // The clickable pieces of the path inside the address pill; the leading ones fall away when
    // the path is too long.
    std::vector<Crumb> Crumbs(Win& w, const D2D1_RECT_F& pill) {
        std::vector<Crumb> out;
        std::vector<core::Crumb> all = core::Breadcrumbs(Path(w));
        if (InBin(w)) all = {{Tr(L"This PC"), L""}, {Tr(L"Recycle Bin"), platform::kRecycleBinView}};
        if (all.empty()) all.push_back({Tr(L"This PC"), L""});
        const float avail = (pill.right - pill.left) - 28.0f - 8.0f;
        std::vector<float> widths;
        for (const core::Crumb& c : all) widths.push_back(TextWidth(c.label, font.Get()) + 14.0f);
        float used = 0;
        std::size_t first = all.size();
        while (first > 0 && (first == all.size() || used + widths[first - 1] <= avail)) {
            used += widths[first - 1] + 12.0f;
            --first;
        }
        float x = pill.left + 28.0f;
        for (std::size_t i = first; i < all.size(); ++i) {
            const float width = std::max(0.0f, std::min(widths[i], pill.right - 6.0f - x));
            out.push_back({D2D1::RectF(x, pill.top + 3.0f, x + width, pill.bottom - 3.0f), all[i].path, all[i].label});
            x += width + 12.0f;
        }
        return out;
    }

    D2D1_RECT_F SideRowRect(Win& w, const ui::ExplorerLayout& l, std::size_t index) {
        float y = l.sidebar.top + 8.0f;
        for (std::size_t i = 0; i < index; ++i) y += w.side[i].glyph ? kSideRowDip : kSideHeaderDip;
        const float h = w.side[index].glyph ? kSideRowDip : kSideHeaderDip;
        return D2D1::RectF(l.sidebar.left + 8.0f, y, l.sidebar.right - 8.0f, y + h);
    }

    // ================================================================ painting
    void Paint(Win& w) {
        if (!w.hwnd) return;
        if (w.choose) SyncChooseName(w);
        RECT client{};
        GetClientRect(w.hwnd, &client);
        if (client.right <= 0 || client.bottom <= 0) return;
        // The surface is kept larger than the client (in steps of 256 px) and only grows: a resize inside
        // the reserve reuses it, so the window never shows a freshly made, still empty surface.
        const auto roundUp = [](int v) { return (v + 255) / 256 * 256; };
        if (!w.surface.Valid()) {
            if (!w.surface.Attach(device, w.hwnd, roundUp(client.right), roundUp(client.bottom), w.dpi)) return;
        } else if (client.right > w.surface.WidthPx() || client.bottom > w.surface.HeightPx()) {
            if (!w.surface.Resize(device, roundUp(std::max<int>(client.right, w.surface.WidthPx())),
                                  roundUp(std::max<int>(client.bottom, w.surface.HeightPx())))) {
                return;
            }
        }
        w.surface.Draw(device, [&](ID2D1DeviceContext* c, float, float) { Render(w, c); });
    }

    void Render(Win& w, ID2D1DeviceContext* c) {
        ComPtr<ID2D1SolidColorBrush> brushHolder;
        c->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), brushHolder.GetAddressOf());
        if (!brushHolder) return;
        ID2D1SolidColorBrush* b = brushHolder.Get();
        const ui::ExplorerLayout l = Layout(w);
        core::ExplorerTab& tab = Tab(w);

        const auto fill = [&](const D2D1_RECT_F& r, float radius, D2D1_COLOR_F color) {
            b->SetColor(color);
            c->FillRoundedRectangle(ui::RoundedRect(r, radius), b);
        };
        const auto text = [&](const std::wstring& s, IDWriteTextFormat* f, const D2D1_RECT_F& r, D2D1_COLOR_F color,
                              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
            b->SetColor(color);
            f->SetTextAlignment(align);
            c->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        const auto glyph = [&](const wchar_t* g, const D2D1_RECT_F& r, D2D1_COLOR_F color, bool tiny = false) {
            text(g, tiny ? iconFontSmall.Get() : iconFont.Get(), r, color, DWRITE_TEXT_ALIGNMENT_CENTER);
        };

        c->Clear(th::BarBg);

        // Tabs.
        const std::vector<Chip> chips = TabChips(w, l);
        for (std::size_t i = 0; i < chips.size(); ++i) {
            const bool active = i == w.tabs.ActiveIndex();
            if (active) fill(chips[i].rect, 7.0f, th::GroupBg);
            text(LeafName(w.tabs.At(i).history.Current()), active ? fontBold.Get() : font.Get(),
                 D2D1::RectF(chips[i].rect.left + 9.0f, chips[i].rect.top, chips[i].close.left, chips[i].rect.bottom),
                 active ? th::Text : th::TextDim);
            if (w.tabs.Count() > 1) glyph(L"", chips[i].close, th::TextDim, true);
        }
        if (!w.choose) glyph(L"", PlusButton(w, l), th::TextDim, true);

        // The window buttons.
        {
            const bool zoomed = IsZoomed(w.hwnd) != 0;
            const struct { const D2D1_RECT_F& r; const wchar_t* g; int id; } buttons[] = {
                {l.minimize, L"\uE921", 1}, {l.maximize, zoomed ? L"\uE923" : L"\uE922", 2}, {l.closeBtn, L"\uE8BB", 3}};
            for (const auto& button : buttons) {
                const bool hot = w.captionHover == button.id;
                if (hot) fill(button.r, 0.0f, button.id == 3 ? th::Danger : th::HoverBg);
                glyph(button.g, button.r, hot && button.id == 3 ? D2D1::ColorF(1, 1, 1, 1) : th::Text, true);
            }
        }
        if (!IsZoomed(w.hwnd)) { // a hairline so the window reads against any wallpaper
            RECT client{};
            GetClientRect(w.hwnd, &client);
            const float k = w.dpi / 96.0f;
            b->SetColor(Alpha(th::Ink, 0.10f));
            c->DrawRoundedRectangle(ui::RoundedRect(D2D1::RectF(0.5f, 0.5f, client.right / k - 0.5f, client.bottom / k - 0.5f), 8.0f),
                                    b, 1.0f);
        }

        // Toolbar: buttons and the address pill.
        const auto button = [&](const D2D1_RECT_F& r, const wchar_t* g, bool enabled) {
            glyph(g, r, enabled ? th::Text : Alpha(th::TextDim, 0.45f));
        };
        button(l.back, L"", tab.history.CanBack());
        button(l.forward, L"", tab.history.CanForward());
        button(l.up, L"", !Path(w).empty());
        button(l.menu, L"\uE712", true);

        fill(l.address, kPillRadius, th::GroupBg);
        if (w.focus == Focus::Address) {
            DrawEdit(c, b, w.addressEdit, l.address, font.Get(), true);
        } else {
            glyph(Path(w).empty() ? L"" : L"",
                  D2D1::RectF(l.address.left + 4.0f, l.address.top, l.address.left + 30.0f, l.address.bottom), th::Accent, true);
            const std::vector<Crumb> crumbs = Crumbs(w, l.address);
            for (std::size_t i = 0; i < crumbs.size(); ++i) {
                text(crumbs[i].label, font.Get(), crumbs[i].rect, th::Text, DWRITE_TEXT_ALIGNMENT_CENTER);
                if (i + 1 < crumbs.size()) {
                    glyph(L"", D2D1::RectF(crumbs[i].rect.right - 2.0f, l.address.top, crumbs[i].rect.right + 12.0f, l.address.bottom),
                          th::TextDim, true);
                }
            }
        }
        // Sidebar.
        if (l.sidebarShown) {
            fill(l.sidebar, kRadius, th::GroupBg);
            const std::wstring here = Path(w);
            for (std::size_t i = 0; i < w.side.size(); ++i) {
                const D2D1_RECT_F r = SideRowRect(w, l, i);
                if (r.bottom > l.sidebar.bottom) break;
                const SideItem& item = w.side[i];
                if (!item.glyph) {
                    const float indent = item.hint ? 24.0f : 10.0f;
                    text(item.label, fontSmall.Get(), D2D1::RectF(r.left + indent, r.top + 6.0f, r.right, r.bottom),
                         item.hint ? Alpha(th::TextDim, 0.7f) : th::TextDim);
                    if (item.fold) glyph(pinsFolded ? L"" : L"", D2D1::RectF(r.right - 28.0f, r.top + 4.0f, r.right - 4.0f, r.bottom), th::TextDim);
                    continue;
                }
                const bool current = _wcsicmp(item.path.c_str(), here.c_str()) == 0;
                if (current) fill(r, 8.0f, th::AccentSoft);
                glyph(item.glyph, D2D1::RectF(r.left + 6.0f, r.top, r.left + 32.0f, r.bottom), current ? th::Text : th::Accent);
                text(item.label, font.Get(), D2D1::RectF(r.left + 38.0f, r.top, r.right - 4.0f, r.bottom), th::Text);
            }
        }

        // The folder card.
        fill(l.content, kRadius, th::GroupBg);
        const ui::DetailColumns cols = ui::ComputeDetailColumns(l.list.right - l.list.left - kGutterDip);
        if (core::IsIconView(tab.view)) {
            DrawGrid(c, b, w, l);
        } else if (tab.view == core::ViewMode::Carousel) {
            DrawCovers(c, b, w, l);
        } else {
            DrawHeader(c, b, w, l, cols);
            DrawRows(c, b, w, l, cols);
        }
        if (w.drag == Win::Drag::Band) {
            const float inset = GridInset(w);
            D2D1_RECT_F r = D2D1::RectF(l.list.left + inset + std::min(w.bandX, w.bandNowX), l.list.top - tab.scroll + std::min(w.bandY, w.bandNowY),
                                        l.list.left + inset + std::max(w.bandX, w.bandNowX), l.list.top - tab.scroll + std::max(w.bandY, w.bandNowY));
            c->PushAxisAlignedClip(l.list, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            b->SetColor(Alpha(th::Accent, 0.16f));
            c->FillRectangle(r, b);
            b->SetColor(Alpha(th::Accent, 0.7f));
            c->DrawRectangle(r, b, 1.0f);
            c->PopAxisAlignedClip();
        }
        DrawStatus(c, b, w, l);
        if (w.choose) DrawFooter(c, b, w, l);
    }

    ID2D1Bitmap* BitmapFor(ID2D1DeviceContext* c, const platform::FileImage& image) {
        const auto hit = bitmaps.find(image.id);
        if (hit != bitmaps.end()) return hit->second.Get();
        if (bitmaps.size() > 3000) bitmaps.clear(); // shortcut: dropped whole when large, recreated on demand
        ComPtr<ID2D1Bitmap> bitmap;
        c->CreateBitmap(D2D1::SizeU(image.width, image.height), image.bgra.data(), image.width * 4,
                        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                        bitmap.GetAddressOf());
        return (bitmaps[image.id] = bitmap).Get();
    }

    void DrawEdit(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, core::TextEdit& edit, const D2D1_RECT_F& area,
                  IDWriteTextFormat* format, bool focused) {
        const D2D1_RECT_F r = D2D1::RectF(area.left + 12.0f, area.top, area.right - 8.0f, area.bottom);
        const std::wstring& t = edit.Text();
        const float selFrom = TextWidth(t.substr(0, edit.SelectionStart()), format);
        const float selTo = TextWidth(t.substr(0, edit.SelectionEnd()), format);
        if (focused && edit.HasSelection()) {
            b->SetColor(th::AccentSoft);
            c->FillRectangle(D2D1::RectF(r.left + selFrom, r.top + 6.0f, r.left + selTo, r.bottom - 6.0f), b);
        }
        b->SetColor(th::Text);
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        c->DrawText(t.c_str(), static_cast<UINT32>(t.size()), format, r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        if (focused) {
            const float x = r.left + TextWidth(t.substr(0, edit.Caret()), format);
            b->SetColor(th::Accent);
            c->FillRectangle(D2D1::RectF(x, r.top + 7.0f, x + 1.5f, r.bottom - 7.0f), b);
        }
    }

    // The covers of the carousel: the focused entry in the middle, a few either side, smaller and fainter.
    struct Cover {
        D2D1_RECT_F box;
        std::size_t index;
        float alpha;
    };
    // Nearest to the middle first, so a click on an overlap takes the nearer one.
    std::vector<Cover> CoversFor(Win& w, const ui::ExplorerLayout& l) {
        std::vector<Cover> out;
        if (w.view.empty() || l.cover.bottom <= l.cover.top) return out;
        const long focus = w.sel.Focus() >= 0 ? w.sel.Focus() : 0;
        const float width = l.cover.right - l.cover.left, height = l.cover.bottom - l.cover.top;
        const float big = std::clamp(height - 72.0f, 48.0f, std::max(48.0f, width * 0.36f));
        const float side = big * 0.62f;
        const float floorY = l.cover.top + std::max(10.0f, (height - big - 56.0f) * 0.5f) + big;
        const float cx = (l.cover.left + l.cover.right) * 0.5f;
        for (long k = 0; k <= 4; ++k) {
            for (int sign : {-1, 1}) {
                if (k == 0 && sign == 1) continue;
                const long index = focus + sign * k;
                if (index < 0 || index >= static_cast<long>(w.view.size())) continue;
                const float size = k == 0 ? big : side;
                const float offset = k == 0 ? 0.0f : big * 0.5f + 12.0f + side * 0.5f + static_cast<float>(k - 1) * side * 0.9f;
                const float centre = cx + sign * offset;
                if (centre - size * 0.5f < l.cover.left || centre + size * 0.5f > l.cover.right) continue;
                out.push_back({D2D1::RectF(centre - size * 0.5f, floorY - size, centre + size * 0.5f, floorY),
                               static_cast<std::size_t>(index), k == 0 ? 1.0f : std::max(0.25f, 0.8f - 0.18f * static_cast<float>(k - 1))});
            }
        }
        return out;
    }

    void DrawCovers(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, Win& w, const ui::ExplorerLayout& l) {
        const std::vector<Cover> covers = CoversFor(w, l);
        if (covers.empty()) return;
        const float scale = w.dpi / 96.0f;
        c->PushAxisAlignedClip(l.cover, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (std::size_t n = covers.size(); n-- > 0;) { // farthest first, the focused one on top
            const Cover& cover = covers[n];
            const core::FsEntry& e = w.view[cover.index];
            const float size = cover.box.right - cover.box.left;
            const auto image = icons.Get(JoinPath(Path(w), e.name), e.dir, static_cast<int>(std::ceil(size * scale)), true, e.modified);
            if (ID2D1Bitmap* bitmap = image ? BitmapFor(c, *image) : nullptr) {
                const float fit = std::min(size / static_cast<float>(image->width), size / static_cast<float>(image->height));
                const float iw = static_cast<float>(image->width) * fit, ih = static_cast<float>(image->height) * fit;
                const float cx = (cover.box.left + cover.box.right) * 0.5f;
                c->DrawBitmap(bitmap, D2D1::RectF(cx - iw * 0.5f, cover.box.bottom - ih, cx + iw * 0.5f, cover.box.bottom), cover.alpha,
                              D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            } else {
                b->SetColor(Alpha(th::HoverBg, cover.alpha));
                c->FillRoundedRectangle(ui::RoundedRect(cover.box, 8.0f), b);
            }
        }
        const core::FsEntry& e = w.view[covers.front().index];
        const float labelTop = covers.front().box.bottom + 6.0f;
        fontBold->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        b->SetColor(th::Text);
        const std::wstring coverName = Shown(e);
        c->DrawText(coverName.c_str(), static_cast<UINT32>(coverName.size()), fontBold.Get(),
                    D2D1::RectF(l.cover.left + 24.0f, labelTop, l.cover.right - 24.0f, labelTop + 20.0f), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        std::wstring detail = e.dir ? TypeName(e) : TypeName(e) + L"  ·  " + core::FormatSize(e.size);
        detail += L"  ·  " + Format(Tr(L"{0} of {1}"), {std::to_wstring(covers.front().index + 1), std::to_wstring(w.view.size())});
        b->SetColor(th::TextDim);
        c->DrawText(detail.c_str(), static_cast<UINT32>(detail.size()), fontSmall.Get(),
                    D2D1::RectF(l.cover.left + 24.0f, labelTop + 20.0f, l.cover.right - 24.0f, labelTop + 38.0f), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        fontBold->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        c->PopAxisAlignedClip();
    }

    void DrawHeader(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, Win& w, const ui::ExplorerLayout& l, const ui::DetailColumns& cols) {
        const core::SortSpec& sort = Tab(w).sort;
        {   // a box over the icon column: click to select everything, or to clear the selection
            const std::size_t chosen = w.sel.SelectedCount();
            const float cy = (l.header.top + l.header.bottom) * 0.5f;
            const D2D1_RECT_F box = D2D1::RectF(l.header.left + 17.0f, cy - 6.5f, l.header.left + 30.0f, cy + 6.5f);
            const D2D1_ROUNDED_RECT shape = ui::RoundedRect(box, 3.0f);
            if (!w.view.empty() && chosen >= w.view.size()) { // all: filled, with a tick
                b->SetColor(th::Accent);
                c->FillRoundedRectangle(shape, b);
                b->SetColor(th::BarBg);
                c->DrawLine(D2D1::Point2F(box.left + 3.0f, cy), D2D1::Point2F(box.left + 5.5f, cy + 2.8f), b, 1.6f);
                c->DrawLine(D2D1::Point2F(box.left + 5.5f, cy + 2.8f), D2D1::Point2F(box.right - 3.0f, cy - 3.0f), b, 1.6f);
            } else if (chosen > 0) { // some: outlined, with a dash
                b->SetColor(th::Accent);
                c->DrawRoundedRectangle(shape, b, 1.3f);
                c->DrawLine(D2D1::Point2F(box.left + 3.5f, cy), D2D1::Point2F(box.right - 3.5f, cy), b, 1.6f);
            } else {
                b->SetColor(Alpha(th::TextDim, 0.8f));
                c->DrawRoundedRectangle(shape, b, 1.2f);
            }
        }
        float x = l.header.left + 14.0f + 32.0f; // where the names start in the rows
        const auto column = [&](const wchar_t* title, float width, core::SortKey key, bool rightAlign) {
            if (width <= 0) return;
            const bool sorted = sort.key == key;
            std::wstring label = title;
            if (sorted) label += sort.ascending ? L"  ↑" : L"  ↓";
            b->SetColor(sorted ? th::Text : th::TextDim);
            fontSmall->SetTextAlignment(rightAlign ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
            c->DrawText(label.c_str(), static_cast<UINT32>(label.size()), fontSmall.Get(),
                        D2D1::RectF(x, l.header.top, x + width - 12.0f, l.header.bottom), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            x += width;
        };
        column(Tr(L"Name"), cols.name - 14.0f - 32.0f, core::SortKey::Name, false);
        column(Tr(L"Modified"), cols.modified, core::SortKey::Modified, false);
        column(Tr(L"Type"), cols.type, core::SortKey::Type, false);
        column(Tr(L"Size"), cols.size, core::SortKey::Size, true);
        b->SetColor(Alpha(th::TextDim, 0.25f));
        c->FillRectangle(D2D1::RectF(l.header.left + 10.0f, l.header.bottom - 1.0f, l.header.right - 10.0f, l.header.bottom), b);
    }

    void DrawGrid(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, Win& w, const ui::ExplorerLayout& l) {
        const ui::ListMetrics m = Metrics(w);
        const float scroll = Tab(w).scroll;
        const float scale = w.dpi / 96.0f;
        const GridSpec spec = SpecFor(Tab(w).view);
        const float kGridCellW = spec.cellW, kGridCellH = spec.cellH, kThumbDip = spec.thumb;
        const int thumbPx = static_cast<int>(std::ceil(kThumbDip * scale));
        const long renaming = RenameRow(w);
        const core::SortSpec& sort = Tab(w).sort;
        const wchar_t* sortedBy = sort.key == core::SortKey::Name       ? Tr(L"Sorted by name")
                                  : sort.key == core::SortKey::Modified ? Tr(L"Sorted by date")
                                  : sort.key == core::SortKey::Type     ? Tr(L"Sorted by type")
                                                                        : Tr(L"Sorted by size");
        const std::wstring hint = std::wstring(sortedBy) + (sort.ascending ? L"  ↑" : L"  ↓");
        b->SetColor(th::TextDim);
        fontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        c->DrawText(hint.c_str(), static_cast<UINT32>(hint.size()), fontSmall.Get(),
                    D2D1::RectF(l.header.left + 16.0f, l.header.top, l.header.right - 16.0f, l.header.bottom), b,
                    D2D1_DRAW_TEXT_OPTIONS_CLIP);

        c->PushAxisAlignedClip(l.list, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const ui::Range range = ui::VisibleRange(m, scroll);
        // Last cell first, so the icon queue (newest first) serves the first visible cell first.
        for (std::size_t i = range.last; i-- > range.first;) {
            const core::FsEntry& e = w.view[i];
            const float top = l.list.top + ui::CellTop(m, i, scroll);
            const float left = l.list.left + 6.0f + ui::CellLeft(m, i);
            const D2D1_RECT_F cell = D2D1::RectF(left + 2.0f, top + 2.0f, left + kGridCellW - 4.0f, top + kGridCellH - 2.0f);
            const bool selected = w.sel.IsSelected(i);
            const bool faded = !selected && IsFaded(e);
            if (selected || static_cast<int>(i) == w.hoverRow) {
                b->SetColor(selected ? th::AccentSoft : th::HoverBg);
                c->FillRoundedRectangle(ui::RoundedRect(cell, 10.0f), b);
            }
            if (static_cast<int>(i) == w.dropRow) {
                b->SetColor(th::Accent);
                c->DrawRoundedRectangle(ui::RoundedRect(cell, 10.0f), b, 2.0f);
            }
            if (static_cast<long>(i) == w.sel.Focus() && w.focus == Focus::List) {
                b->SetColor(th::Accent);
                c->DrawRoundedRectangle(ui::RoundedRect(cell, 10.0f), b, 1.5f);
            }
            const float boxX = (cell.left + cell.right - kThumbDip) * 0.5f;
            const D2D1_RECT_F box = D2D1::RectF(boxX, cell.top + 8.0f, boxX + kThumbDip, cell.top + 8.0f + kThumbDip);
            const auto image = icons.Get(JoinPath(Path(w), e.name), e.dir, thumbPx, true, e.modified);
            if (ID2D1Bitmap* bitmap = image ? BitmapFor(c, *image) : nullptr) {
                const float fit = std::min(kThumbDip / static_cast<float>(image->width), kThumbDip / static_cast<float>(image->height));
                const float dw = static_cast<float>(image->width) * fit, dh = static_cast<float>(image->height) * fit;
                const float cx = (box.left + box.right) * 0.5f, cy = (box.top + box.bottom) * 0.5f;
                c->DrawBitmap(bitmap, D2D1::RectF(cx - dw * 0.5f, cy - dh * 0.5f, cx + dw * 0.5f, cy + dh * 0.5f),
                              faded ? 0.5f : 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            } else {
                b->SetColor(Alpha(th::TextDim, 0.12f));
                c->FillRoundedRectangle(
                    ui::RoundedRect(D2D1::RectF(box.left + 14.0f, box.top + 14.0f, box.right - 14.0f, box.bottom - 14.0f), 10.0f), b);
            }
            if (static_cast<long>(i) == renaming) {
                const D2D1_RECT_F field = D2D1::RectF(cell.left + 2.0f, box.bottom + 3.0f, cell.right - 2.0f, cell.bottom - 3.0f);
                b->SetColor(th::HoverBg);
                c->FillRoundedRectangle(ui::RoundedRect(field, 6.0f), b);
                b->SetColor(th::Accent);
                c->DrawRoundedRectangle(ui::RoundedRect(field, 6.0f), b, 1.5f);
                DrawEdit(c, b, w.renameEdit, field, fontGrid.Get(), true);
            } else {
                b->SetColor(Faded(th::Text, faded));
                const std::wstring gridName = Shown(e);
                c->DrawText(gridName.c_str(), static_cast<UINT32>(gridName.size()), fontGrid.Get(),
                            D2D1::RectF(cell.left + 4.0f, box.bottom + 4.0f, cell.right - 4.0f, cell.bottom - 2.0f), b,
                            D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
        const ui::Thumb thumb = ui::ScrollThumb(m, scroll);
        if (thumb.height > 0) {
            b->SetColor(Alpha(th::TextDim, 0.4f));
            c->FillRoundedRectangle(ui::RoundedRect(D2D1::RectF(l.list.right - 8.0f, l.list.top + thumb.top + 2.0f, l.list.right - 4.0f,
                                                                  l.list.top + thumb.top + thumb.height - 2.0f),
                                                      2.0f),
                                    b);
        }
        c->PopAxisAlignedClip();
        if (w.view.empty() && !w.loading) {
            const std::wstring message = w.error ? Tr(L"This folder can't be opened")
                                                 : (!Tab(w).filter.empty() ? Tr(L"No matches") : Tr(L"This folder is empty"));
            b->SetColor(th::TextDim);
            font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            c->DrawText(message.c_str(), static_cast<UINT32>(message.size()), font.Get(), l.list, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

    void DrawRows(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, Win& w, const ui::ExplorerLayout& l, const ui::DetailColumns& cols) {
        const ui::ListMetrics m = Metrics(w);
        const float scroll = Tab(w).scroll;
        c->PushAxisAlignedClip(l.list, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        const ui::Range range = ui::VisibleRange(m, scroll);
        const float scale = w.dpi / 96.0f;
        const int iconPx = static_cast<int>(std::ceil(kIconDip * scale));
        const long renaming = RenameRow(w);
        if (w.focus == Focus::Rename && renaming < 0) w.focus = Focus::List; // the file went away while editing
        // Bottom row first: the icon queue serves the newest request first, so the top row arrives first.
        for (std::size_t i = range.last; i-- > range.first;) {
            const core::FsEntry& e = w.view[i];
            const float top = l.list.top + ui::CellTop(m, i, scroll);
            const D2D1_RECT_F row = D2D1::RectF(l.list.left + 6.0f, top + 1.0f, l.list.right - 12.0f - kGutterDip, top + kRowDip - 1.0f);
            const bool selected = w.sel.IsSelected(i);
            const bool faded = !selected && IsFaded(e);
            if (selected || static_cast<int>(i) == w.hoverRow) {
                b->SetColor(selected ? Alpha(th::Accent, 0.2f) : th::HoverBg);
                c->FillRoundedRectangle(ui::RoundedRect(row, 3.0f), b);
            }
            if (static_cast<int>(i) == w.dropRow) { // a folder files are being dragged over
                b->SetColor(th::Accent);
                c->DrawRoundedRectangle(ui::RoundedRect(row, 3.0f), b, 2.0f);
            }
            if (static_cast<long>(i) == w.sel.Focus() && w.focus == Focus::List) {
                b->SetColor(th::Accent);
                c->FillRoundedRectangle(
                    ui::RoundedRect(D2D1::RectF(row.left, row.top + 6.0f, row.left + 3.0f, row.bottom - 6.0f), 1.5f), b);
            }
            float x = l.list.left + 14.0f;
            const auto image = icons.Get(JoinPath(Path(w), e.name), e.dir, iconPx, false, e.modified);
            if (ID2D1Bitmap* bitmap = image ? BitmapFor(c, *image) : nullptr) {
                const float cy = (row.top + row.bottom) * 0.5f;
                c->DrawBitmap(bitmap, D2D1::RectF(x + 2.0f, cy - kIconDip * 0.5f, x + 2.0f + kIconDip, cy + kIconDip * 0.5f),
                              faded ? 0.5f : 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            } else {
                b->SetColor(Faded(e.dir ? th::Accent : th::TextDim, faded));
                iconFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                const wchar_t* g = e.dir ? (e.name.size() == 3 && e.name[1] == L':' ? L"" : L"") : L"";
                // the same 16 dip box the bitmap icons use, so the two kinds line up
                c->DrawText(g, 1, iconFont.Get(), D2D1::RectF(x + 2.0f, row.top, x + 2.0f + kIconDip, row.bottom), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            const auto cell = [&](const std::wstring& s, float xLeft, float width, D2D1_COLOR_F color, bool right) {
                if (width <= 0) return;
                b->SetColor(Faded(color, faded));
                font->SetTextAlignment(right ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING);
                c->DrawText(s.c_str(), static_cast<UINT32>(s.size()), font.Get(),
                            D2D1::RectF(xLeft, row.top, xLeft + width - 12.0f, row.bottom), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            };
            if (static_cast<long>(i) == renaming) {
                const D2D1_RECT_F field = D2D1::RectF(x + 26.0f, row.top + 3.0f, x + cols.name - 20.0f, row.bottom - 3.0f);
                b->SetColor(th::HoverBg);
                c->FillRoundedRectangle(ui::RoundedRect(field, 6.0f), b);
                b->SetColor(th::Accent);
                c->DrawRoundedRectangle(ui::RoundedRect(field, 6.0f), b, 1.5f);
                DrawEdit(c, b, w.renameEdit, field, font.Get(), true);
            } else {
                cell(Shown(e), x + 32.0f, cols.name - 14.0f - 32.0f, th::Text, false);
            }
            x += cols.name - 14.0f;
            cell(FormatDate(e.modified), x, cols.modified, th::TextDim, false);
            x += cols.modified;
            cell(TypeName(e), x, cols.type, th::TextDim, false);
            x += cols.type;
            cell(e.dir ? L"" : core::FormatSize(e.size), x, cols.size, th::TextDim, true);
        }
        // A thin scrollbar thumb, only when there is more than fits.
        const ui::Thumb thumb = ui::ScrollThumb(m, scroll);
        if (thumb.height > 0) {
            b->SetColor(Alpha(th::TextDim, 0.4f));
            c->FillRoundedRectangle(ui::RoundedRect(D2D1::RectF(l.list.right - 8.0f, l.list.top + thumb.top + 2.0f, l.list.right - 4.0f,
                                                                  l.list.top + thumb.top + thumb.height - 2.0f),
                                                      2.0f),
                                    b);
        }
        c->PopAxisAlignedClip();
        if (w.view.empty() && !w.loading) {
            const std::wstring message = w.error ? Tr(L"This folder can't be opened")
                                                 : (!Tab(w).filter.empty() ? Tr(L"No matches") : Tr(L"This folder is empty"));
            b->SetColor(th::TextDim);
            font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            c->DrawText(message.c_str(), static_cast<UINT32>(message.size()), font.Get(), l.list, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

    static const wchar_t* ViewGlyph(core::ViewMode mode) {
        switch (mode) {
        case core::ViewMode::Grid: return L"\uE80A";
        case core::ViewMode::GridLarge: return L"\uE8A9";
        case core::ViewMode::GridXL: return L"\uE7B3";
        case core::ViewMode::Carousel: return L"\uE8B9";
        default: return L"\uE8FD";
        }
    }
    static const wchar_t* ViewName(core::ViewMode mode) {
        switch (mode) {
        case core::ViewMode::Grid: return Tr(L"Icons");
        case core::ViewMode::GridLarge: return Tr(L"Large icons");
        case core::ViewMode::GridXL: return Tr(L"Extra large");
        case core::ViewMode::Carousel: return Tr(L"Carousel");
        default: return Tr(L"Details");
        }
    }

    // The bottom bar: the filter on the left, then notes and the selection, the folder and file counts,
    // and the button that picks the view.
    void DrawStatus(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, Win& w, const ui::ExplorerLayout& l) {
        const core::ExplorerTab& tab = Tab(w);
        const auto fillRound = [&](const D2D1_RECT_F& r, float radius, D2D1_COLOR_F color) {
            b->SetColor(color);
            c->FillRoundedRectangle(ui::RoundedRect(r, radius), b);
        };
        const auto glyphIn = [&](const wchar_t* g, const D2D1_RECT_F& r, D2D1_COLOR_F color) {
            b->SetColor(color);
            iconFontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            c->DrawText(g, 1, iconFontSmall.Get(), r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        const auto textIn = [&](const std::wstring& t, const D2D1_RECT_F& r, D2D1_COLOR_F color, DWRITE_TEXT_ALIGNMENT align) {
            b->SetColor(color);
            fontSmall->SetTextAlignment(align);
            c->DrawText(t.c_str(), static_cast<UINT32>(t.size()), fontSmall.Get(), r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        const D2D1_COLOR_F field = Alpha(th::TextDim, 0.14f);

        std::size_t folders = 0, selFolders = 0, selFiles = 0;
        unsigned long long bytes = 0;
        for (const core::FsEntry& e : w.view) folders += e.dir ? 1 : 0;
        const std::size_t files = w.view.size() - folders;
        for (std::size_t row : w.sel.Rows()) {
            if (row >= w.view.size()) continue;
            if (w.view[row].dir) ++selFolders; else { ++selFiles; bytes += w.view[row].size; }
        }

        if (l.filterShown) {
            fillRound(l.filter, 7.0f, field);
            glyphIn(L"\uE721", D2D1::RectF(l.filter.left + 2.0f, l.filter.top, l.filter.left + 26.0f, l.filter.bottom), th::TextDim);
            const D2D1_RECT_F inner = D2D1::RectF(l.filter.left + 22.0f, l.filter.top, l.filter.right, l.filter.bottom);
            if (w.focus == Focus::Filter || !tab.filter.empty()) {
                DrawEdit(c, b, w.filterEdit, inner, fontSmall.Get(), w.focus == Focus::Filter);
            } else {
                const std::wstring hint = TrN(static_cast<long long>(w.view.size()), L"Filter {0} item...|Filter {0} items...");
                textIn(hint, D2D1::RectF(inner.left + 12.0f, inner.top, inner.right, inner.bottom), Alpha(th::TextDim, 0.8f),
                       DWRITE_TEXT_ALIGNMENT_LEADING);
            }
        }

        std::wstring info;
        if (!w.note.empty()) {
            info = w.note;
        } else if (w.loading) {
            info = Tr(L"Loading...");
        } else if (w.sel.SelectedCount() > 0) {
            info = TrN(static_cast<long long>(w.sel.SelectedCount()), L"{0} selected|{0} selected");
            if (bytes > 0) info += L" (" + core::FormatSize(bytes) + L")";
            if (InBin(w) && w.sel.SelectedCount() == 1 && w.sel.Focus() >= 0 && static_cast<std::size_t>(w.sel.Focus()) < w.view.size()) {
                info += L"   ·   " + Format(Tr(L"deleted from {0}"), {w.view[static_cast<std::size_t>(w.sel.Focus())].origin});
            }
        }
        textIn(info, l.info, th::TextDim, DWRITE_TEXT_ALIGNMENT_LEADING);

        if (l.filterShown) {
            const float mid = (l.counts.left + l.counts.right) * 0.5f;
            const auto count = [&](float left, float right, const wchar_t* g, std::size_t selected, std::size_t total) {
                glyphIn(g, D2D1::RectF(left, l.counts.top, left + 22.0f, l.counts.bottom), th::Accent);
                const std::wstring t = selected > 0 ? std::to_wstring(selected) + L"/" + std::to_wstring(total) : std::to_wstring(total);
                textIn(t, D2D1::RectF(left + 24.0f, l.counts.top, right, l.counts.bottom), th::Text, DWRITE_TEXT_ALIGNMENT_LEADING);
            };
            count(l.counts.left, mid, L"\uE8B7", selFolders, folders);
            count(mid, l.counts.right, L"\uE7C3", selFiles, files);
        }

        fillRound(l.view, 7.0f, w.viewHover ? th::HoverBg : field);
        const float wide = l.view.right - l.view.left;
        glyphIn(ViewGlyph(tab.view), D2D1::RectF(l.view.left + 4.0f, l.view.top, l.view.left + 28.0f, l.view.bottom), th::Accent);
        if (wide > 60.0f) {
            textIn(ViewName(tab.view), D2D1::RectF(l.view.left + 30.0f, l.view.top, l.view.right - 20.0f, l.view.bottom), th::Text,
                   DWRITE_TEXT_ALIGNMENT_LEADING);
            glyphIn(L"\uE70D", D2D1::RectF(l.view.right - 22.0f, l.view.top, l.view.right - 4.0f, l.view.bottom), th::TextDim);
        }
    }

    // ================================================================ file operations
    static bool PathExists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

    static bool IsFolderPath(const std::wstring& path) {
        const DWORD attrs = GetFileAttributesW(path.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
    }

    void Note(Win& w, std::wstring text) {
        w.note = std::move(text);
        Paint(w);
    }

    std::vector<std::wstring> SelectedPaths(Win& w) {
        std::vector<std::wstring> out;
        if (Virtual(w)) return out; // "This PC" lists drives and the bin holds deleted items: not files to operate on
        for (std::size_t row : w.sel.Rows()) {
            if (row < w.view.size()) out.push_back(JoinPath(Path(w), w.view[row].name));
        }
        return out;
    }

    // Runs `work` with the window locked: the shell's progress dialog pumps messages, and a click or a
    // close meanwhile must not reach a half-finished operation.
    template <class F>
    void Busy(Win& w, F work) {
        w.busy = true;
        work();
        w.busy = false; // closing is refused while busy, so `w` is still there
    }

    // Runs `work` on its own thread and then `then` back on the UI thread. The operations here can take
    // minutes (emptying the bin, copying a big folder) and this one thread serves every explorer window,
    // so they must not run on it. The window ignores input and refuses to close until `then` has run.
    void Background(Win& w, std::function<void()> work, std::function<void(Win&)> then) {
        w.busy = true;
        Note(w, Tr(L"Working..."));
        const unsigned id = w.id;
        const HWND notify = messageWindow;
        ++tasks;
        std::thread([this, id, notify, work = std::move(work), then = std::move(then)] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            work();
            if (SUCCEEDED(com)) CoUninitialize();
            auto* last = new std::function<void()>([this, id, then] {
                if (Win* target = Find(id)) {
                    target->busy = false;
                    then(*target);
                }
            });
            if (!PostMessageW(notify, kWmTask, 0, reinterpret_cast<LPARAM>(last))) delete last;
            --tasks; // `this` is not touched after this
        }).detach();
    }

    platform::OpOptions OwnedBy(Win& w) {
        platform::OpOptions options;
        options.owner = w.hwnd;
        return options;
    }

    // Tells what happened and reloads the folder. `focusName`, when given, is the item the list lands on.
    void Finish(Win& w, const platform::OpResult& result, const std::wstring& done, const std::wstring& focusName = L"") {
        Note(w, result.ok ? done : (result.cancelled && result.error.empty() ? std::wstring(Tr(L"Cancelled")) : result.error));
        Reload(w, true);
        if (!focusName.empty()) {
            w.keepSelected.clear();
            Tab(w).focusName = focusName; // read when the listing arrives
        }
    }

    void CopyOrCut(Win& w, bool cut) {
        const std::vector<std::wstring> paths = SelectedPaths(w);
        if (paths.empty()) return;
        if (!platform::SetFileClipboard(w.hwnd, paths, cut)) return Note(w, Tr(L"The clipboard is busy"));
        const long long count = static_cast<long long>(paths.size());
        Note(w, cut ? TrN(count, L"Cut {0} item|Cut {0} items") : TrN(count, L"Copied {0} item|Copied {0} items"));
    }

    void CopyPath(Win& w) {
        std::vector<std::wstring> paths = SelectedPaths(w);
        if (paths.empty()) paths.push_back(Path(w));
        std::wstring text;
        for (const std::wstring& p : paths) text += (text.empty() ? L"" : L"\r\n") + p;
        if (text.empty() || !platform::SetClipboardText(w.hwnd, text)) return;
        Note(w, paths.size() == 1 ? Tr(L"Path copied") : Tr(L"Paths copied"));
    }

    void Paste(Win& w) {
        if (Virtual(w)) return Note(w, Tr(L"Open a folder to paste into"));
        const platform::ClipFiles clip = platform::GetFileClipboard(w.hwnd);
        if (clip.paths.empty()) return Note(w, Tr(L"There are no files to paste"));
        Transfer(w, clip.paths, clip.cut, Path(w), true);
    }

    // Copies or moves `paths` into `folder`: the plan, the conflict question, the operation and the undo
    // entry. Paste and drop both come here.
    void Transfer(Win& w, const std::vector<std::wstring>& paths, bool cut, const std::wstring& folder, bool fromClipboard) {
        if (folder.empty()) return;
        const core::TransferKind kind = cut ? core::TransferKind::Move : core::TransferKind::Copy;
        const std::wstring dest = platform::CanonicalPath(folder);
        std::vector<core::TransferSource> sources;
        for (const std::wstring& p : paths) {
            if (PathExists(p)) sources.push_back({platform::CanonicalPath(p), IsFolderPath(p)});
        }
        if (sources.empty()) return Note(w, Tr(L"Those files are not there any more"));

        core::TransferPlan plan = core::PlanTransfer(kind, sources, dest, core::Conflict::Ask, PathExists);
        if (!plan.error.empty()) return Note(w, plan.error);
        if (!plan.conflicts.empty()) {
            const std::wstring question = TrN(static_cast<long long>(plan.conflicts.size()), L"{0} item already exists in this folder.|{0} items already exist in this folder.") +
                                          L"\n\n" + Tr(L"Yes: replace them\nNo: keep both\nCancel: paste nothing");
            w.busy = true; // the question is modal: the window must not close under it
            const int answer = MessageBoxW(w.hwnd, question.c_str(), Tr(L"Paste"), MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2);
            w.busy = false;
            if (answer != IDYES && answer != IDNO) return;
            plan = core::PlanTransfer(kind, sources, dest, answer == IDYES ? core::Conflict::Replace : core::Conflict::KeepBoth, PathExists);
        }
        if (plan.items.empty()) return Note(w, plan.skipped.empty() ? Tr(L"Nothing to paste") : Tr(L"Nothing was pasted"));

        const auto result = std::make_shared<platform::OpResult>();
        const platform::OpOptions options = OwnedBy(w);
        const std::vector<core::PlannedItem> items = plan.items;
        Background(w, [=] { *result = platform::TransferItems(kind, items, dest, options); }, [=](Win& win) {
            if (result->ok) {
                core::UndoEntry entry;
                entry.kind = cut ? core::UndoKind::Move : core::UndoKind::Copy;
                entry.label = cut ? TrN(static_cast<long long>(items.size()), L"Move {0} item|Move {0} items") : TrN(static_cast<long long>(items.size()), L"Copy {0} item|Copy {0} items");
                for (const core::PlannedItem& item : items) {
                    entry.replacedSomething = entry.replacedSomething || item.replace;
                    entry.pairs.push_back({item.source, JoinPath(dest, item.destName)});
                    if (cut) FollowPins(item.source, JoinPath(dest, item.destName));
                }
                win.undo.Push(std::move(entry));
                if (cut && fromClipboard) platform::ClearClipboard(win.hwnd); // what was cut is no longer where it was
            }
            Finish(win, *result, cut ? TrN(static_cast<long long>(items.size()), L"Moved {0} item|Moved {0} items") : TrN(static_cast<long long>(items.size()), L"Copied {0} item|Copied {0} items"));
        });
    }

    void DeleteSelection(Win& w, bool permanent) {
        const std::vector<std::wstring> paths = SelectedPaths(w);
        if (paths.empty()) return;
        const auto result = std::make_shared<platform::OpResult>();
        const platform::OpOptions options = OwnedBy(w);
        Background(w, [=] {
            *result = permanent ? platform::DeleteItemsPermanently(paths, options) : platform::TrashItems(paths, options);
        }, [=](Win& win) {
            if (result->ok && !permanent) { // a delete to the bin can be undone: the entry names where each item was
                core::UndoEntry entry;
                entry.kind = core::UndoKind::Trash;
                entry.label = TrN(static_cast<long long>(paths.size()), L"Delete {0} item|Delete {0} items");
                for (const std::wstring& p : paths) entry.pairs.push_back({p, L""});
                win.undo.Push(std::move(entry));
            }
            Finish(win, *result, permanent ? TrN(static_cast<long long>(paths.size()), L"Deleted {0} item|Deleted {0} items")
                                           : TrN(static_cast<long long>(paths.size()), L"Moved to the Recycle Bin: {0} item|Moved to the Recycle Bin: {0} items"));
        });
    }

    void NewItem(Win& w, bool folder) {
        const std::wstring parent = Path(w);
        if (Virtual(w)) return Note(w, Tr(L"Open a folder first"));
        const std::wstring name = core::UniqueName(folder ? Tr(L"New folder") : Tr(L"New file.txt"), folder,
                                                   [&](const std::wstring& n) { return PathExists(JoinPath(parent, n)); });
        const platform::OpResult result = folder ? platform::CreateFolder(parent, name) : platform::CreateEmptyFile(parent, name);
        if (result.ok) {
            w.undo.Push({core::UndoKind::Create, {{L"", JoinPath(parent, name)}}, false, Format(Tr(L"New {0}"), {name})});
        }
        Finish(w, result, Format(Tr(L"Created {0}"), {name}), name);
    }

    void UndoLast(Win& w) {
        std::optional<core::UndoEntry> entry = w.undo.Pop();
        if (!entry) return Note(w, Tr(L"Nothing to undo"));
        const auto last = std::make_shared<platform::OpResult>();
        last->ok = true;
        const platform::OpOptions options = OwnedBy(w);
        const HWND owner = w.hwnd;
        const core::UndoEntry undone = *entry;
        Background(w, [=] {
            for (const core::UndoAction& action : core::PlanUndo(undone)) {
                platform::OpResult result;
                switch (action.step) {
                case core::UndoStep::RenameBack: result = platform::RenameItem(action.path, LeafName(action.target), options); break;
                case core::UndoStep::MoveBack: {
                    // Not a replace: if the old name has been taken since, the shell keeps both.
                    const core::PlannedItem item{action.path, LeafName(action.target), false};
                    result = platform::TransferItems(core::TransferKind::Move, {item}, core::ParentPath(action.target), options);
                    break;
                }
                case core::UndoStep::Trash: result = platform::TrashItems({action.path}, options); break;
                case core::UndoStep::Restore: result = platform::RestoreFromRecycleBin(action.path, owner); break;
                }
                if (!result.ok) {
                    *last = result;
                    break;
                }
            }
        }, [=](Win& win) {
            Finish(win, *last, undone.replacedSomething ? Format(Tr(L"Undid: {0} (what it replaced cannot be brought back)"), {undone.label})
                                                     : Format(Tr(L"Undid: {0}"), {undone.label}));
        });
    }

    core::TextEdit& FieldEdit(Win& w) {
        if (w.focus == Focus::Name && w.choose) return w.choose->nameEdit;
        return w.focus == Focus::Address ? w.addressEdit : w.focus == Focus::Rename ? w.renameEdit : w.filterEdit;
    }

    long RenameRow(Win& w) {
        if (w.focus != Focus::Rename) return -1;
        for (std::size_t i = 0; i < w.view.size(); ++i) {
            if (w.view[i].name == w.renameFrom) return static_cast<long>(i);
        }
        return -1;
    }

    void StartRename(Win& w) {
        if (w.focus != Focus::List || Virtual(w) || w.sel.Focus() < 0) return;
        const std::size_t row = static_cast<std::size_t>(w.sel.Focus());
        if (row >= w.view.size()) return;
        w.renameFrom = w.view[row].name;
        w.renameEdit.SetText(w.renameFrom);
        w.renameEdit.SelectRange(0, core::StemLength(w.renameFrom, w.view[row].dir)); // the extension stays out of the selection
        w.focus = Focus::Rename;
        Reveal(w);
        Paint(w);
    }

    void CancelRename(Win& w) {
        if (w.focus != Focus::Rename) return;
        w.focus = Focus::List;
        Paint(w);
    }

    void CommitRename(Win& w) {
        if (w.focus != Focus::Rename) return;
        const std::wstring name = w.renameEdit.Text();
        if (name == w.renameFrom) return CancelRename(w);
        if (const std::wstring problem = core::NameProblem(name); !problem.empty()) return Note(w, problem); // keep editing
        const std::wstring folder = Path(w);
        const std::wstring from = JoinPath(folder, w.renameFrom), to = JoinPath(folder, name);
        // Changing only the case of a name is fine; any other name that is taken is not ours to replace.
        if (_wcsicmp(w.renameFrom.c_str(), name.c_str()) != 0 && PathExists(to)) return Note(w, Format(Tr(L"\"{0}\" already exists"), {name}));
        w.focus = Focus::List;
        platform::OpResult result;
        Busy(w, [&] { result = platform::RenameItem(from, name, OwnedBy(w)); });
        if (result.ok) {
            w.undo.Push({core::UndoKind::Rename, {{from, to}}, false, Format(Tr(L"Rename {0}"), {w.renameFrom})});
            FollowPins(from, to);
        }
        Finish(w, result, Format(Tr(L"Renamed to {0}"), {name}), name);
    }

    // ================================================================ recycle bin view
    // The Recycle Bin is a place of its own (path `platform::kRecycleBinView`): nothing in it can be
    // opened, renamed, pasted into or deleted from here, only restored or emptied.
    bool InBin(Win& w) { return Path(w) == platform::kRecycleBinView; }
    bool Virtual(Win& w) { return Path(w).empty() || InBin(w); } // "This PC" and the bin hold no real files

    void RestoreSelection(Win& w) {
        std::vector<std::wstring> originals;
        for (std::size_t row : w.sel.Rows()) {
            if (row < w.view.size() && !w.view[row].origin.empty()) originals.push_back(JoinPath(w.view[row].origin, w.view[row].name));
        }
        if (originals.empty()) return Note(w, Tr(L"Select what to restore"));
        struct Outcome { std::size_t restored = 0; std::wstring problem; };
        const auto outcome = std::make_shared<Outcome>();
        const HWND owner = w.hwnd;
        Background(w, [=] {
            for (const std::wstring& original : originals) {
                const platform::OpResult r = platform::RestoreFromRecycleBin(original, owner);
                if (r.ok) ++outcome->restored; else if (outcome->problem.empty()) outcome->problem = r.error;
            }
        }, [=](Win& win) {
            Reload(win, true);
            Note(win, outcome->problem.empty() ? TrN(static_cast<long long>(outcome->restored), L"Restored {0} item|Restored {0} items") : outcome->problem);
        });
    }

    // ================================================================ choose state
    void PrepareChooser(Win& w) {
        Chooser& c = *w.choose;
        const core::ChooseRequest& r = c.request;
        c.filter = r.filters.empty() ? 0 : std::min<std::size_t>(static_cast<std::size_t>(std::max(0, r.filterIndex)), r.filters.size() - 1);
        const HWND owner = reinterpret_cast<HWND>(static_cast<UINT_PTR>(r.owner));
        if (r.owner && IsWindow(owner)) {
            SetWindowLongPtrW(w.hwnd, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
            // An owned window sits above its owner only among windows of the same band: over a topmost owner
            // (Bruma's settings) it has to be topmost too, or it opens behind it.
            if (GetWindowLongPtrW(owner, GWL_EXSTYLE) & WS_EX_TOPMOST) {
                SetWindowPos(w.hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
            SetTimer(w.hwnd, kOwnerTimer, 500, nullptr);
        }
        if (!r.title.empty()) SetWindowTextW(w.hwnd, r.title.c_str());
        if (r.kind == core::ChooseKind::Save) {
            FillName(w, r.fileName, true);
            c.named = r.fileName;
            w.focus = Focus::Name;
        } else {
            Tab(w).focusName = r.fileName;
        }
    }

    // Puts a file name in the field. Saving with extensions hidden shows the stem only (the extension comes back
    // with the answer), so what is selected and typed over is the name and nothing else.
    void FillName(Win& w, const std::wstring& full, bool select) {
        Chooser& c = *w.choose;
        c.hiddenExt.clear();
        std::wstring shown = full;
        if (c.request.kind == core::ChooseKind::Save && !showExtensions) {
            const std::size_t stem = core::StemLength(full, false);
            c.hiddenExt = full.substr(stem);
            shown = full.substr(0, stem);
        }
        c.nameEdit.SetText(shown);
        if (select) c.nameEdit.SelectRange(0, c.hiddenExt.empty() ? core::StemLength(shown, false) : shown.size()); // typing replaces the name, the extension stays
    }

    // The name field follows the selected file, as in any file dialog.
    void SyncChooseName(Win& w) {
        Chooser& c = *w.choose;
        if (c.request.kind == core::ChooseKind::Folder || w.focus == Focus::Name) return;
        if (w.sel.SelectedCount() != 1 || w.sel.Focus() < 0 || static_cast<std::size_t>(w.sel.Focus()) >= w.view.size()) return;
        const core::FsEntry& e = w.view[static_cast<std::size_t>(w.sel.Focus())];
        if (e.dir || e.name == c.named) return;
        c.named = e.name;
        FillName(w, e.name, false);
    }

    static bool IsDirectory(const std::wstring& path) {
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    static bool Exists(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

    // Hands the answer back and closes the window. `w` is gone afterwards.
    // Closes a choose window. The program's window goes back in front while this one still holds the
    // foreground: once it is gone Windows picks whatever is next in the z-order, and the program ends up
    // behind or minimized.
    void CloseChooser(Win& w) {
        if (w.choose) {
            const HWND owner = reinterpret_cast<HWND>(static_cast<UINT_PTR>(w.choose->request.owner));
            if (w.choose->request.owner && IsWindow(owner)) {
                EnableWindow(owner, TRUE); // the dialog DLL disabled it for the duration
                if (IsIconic(owner)) ShowWindow(owner, SW_RESTORE);
                SetForegroundWindow(owner);
            }
        }
        DestroyWindow(w.hwnd);
    }

    void ChooseFinish(Win& w, std::vector<std::wstring> paths) {
        Chooser& c = *w.choose;
        c.done = true;
        if (c.filterOut) *c.filterOut = static_cast<int>(c.filter);
        c.promise->set_value(std::move(paths));
        CloseChooser(w);
    }

    // The accept button, Enter in the name field, a double click on a file.
    void ChooseAccept(Win& w) {
        SyncChooseName(w);
        Chooser& c = *w.choose;
        const core::ChooseRequest& r = c.request;
        const std::wstring here = Path(w);
        const auto fail = [&](const wchar_t* why) {
            Note(w, why);
            Paint(w);
        };
        std::wstring typed = c.nameEdit.Text();
        while (!typed.empty() && typed.back() == L' ') typed.pop_back();
        while (!typed.empty() && typed.front() == L' ') typed.erase(typed.begin());
        const bool anywhere = typed.find_first_of(L"\\/:") != std::wstring::npos; // a path, not just a name
        const auto place = [&](const std::wstring& name) { return anywhere ? name : JoinPath(here, name); };

        std::vector<std::wstring> out;
        if (r.kind == core::ChooseKind::Folder) {
            const long focus = w.sel.Focus();
            if (w.sel.SelectedCount() == 1 && focus >= 0 && static_cast<std::size_t>(focus) < w.view.size() && w.view[static_cast<std::size_t>(focus)].dir) {
                out.push_back(JoinPath(here, w.view[static_cast<std::size_t>(focus)].name));
            } else if (!here.empty() && !InBin(w)) {
                out.push_back(here);
            } else {
                return fail(Tr(L"Pick a folder first"));
            }
        } else if (r.kind == core::ChooseKind::Save) {
            if (typed.empty()) return fail(Tr(L"Type a name for the file"));
            if (here.empty() && !anywhere) return fail(Tr(L"Open a folder first"));
            if (!anywhere && !core::ValidFileName(typed)) return fail(Tr(L"That is not a valid file name"));
            std::wstring named = typed;
            if (!c.hiddenExt.empty()) { // the extension the field left out goes back, unless it was typed anyway
                const std::size_t at = typed.size() >= c.hiddenExt.size() ? typed.size() - c.hiddenExt.size() : std::wstring::npos;
                if (at == std::wstring::npos || _wcsicmp(typed.c_str() + at, c.hiddenExt.c_str()) != 0) named += c.hiddenExt;
            } else if (!anywhere) {
                named = core::WithDefaultExt(typed, r.defaultExt);
            }
            const std::wstring target = place(named);
            if (IsDirectory(target)) return GoTo(w, target);
            if (Exists(target)) {
                int answer = IDNO;
                Busy(w, [&] {
                    answer = MessageBoxW(w.hwnd, Format(Tr(L"{0} already exists.\nDo you want to replace it?"), {target}).c_str(), Tr(L"Save"),
                                         MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);
                });
                if (answer != IDYES) return;
            }
            out.push_back(target);
        } else {
            for (std::size_t row : w.sel.Rows()) {
                if (row < w.view.size() && !w.view[row].dir) out.push_back(JoinPath(here, w.view[row].name));
            }
            if (out.size() > 1 && r.kind == core::ChooseKind::Open) out.resize(1);
            if (out.empty()) {
                if (typed.empty()) return fail(Tr(L"Select a file"));
                const std::wstring target = place(typed);
                if (IsDirectory(target)) return GoTo(w, target);
                if (!Exists(target)) return fail(Tr(L"That file does not exist"));
                out.push_back(target);
            }
        }
        ChooseFinish(w, std::move(out));
    }

    // The file type field: a menu of the types the program offered.
    void ShowTypeMenu(Win& w) {
        if (!popupReady || popup.Visible() || !w.choose || w.choose->request.filters.empty()) return;
        if (tipReady) tip.Hide();
        const ui::ExplorerLayout l = Layout(w);
        const float scale = w.dpi / 96.0f;
        POINT origin{0, 0};
        ClientToScreen(w.hwnd, &origin);
        const RECT anchor{origin.x + static_cast<LONG>(l.chooseType.left * scale), origin.y + static_cast<LONG>(l.chooseType.top * scale),
                          origin.x + static_cast<LONG>(l.chooseType.right * scale), origin.y + static_cast<LONG>(l.chooseType.bottom * scale)};
        std::vector<MenuItem> items;
        const auto& filters = w.choose->request.filters;
        for (std::size_t i = 0; i < filters.size(); ++i) {
            MenuItem item;
            item.id = static_cast<int>(i) + 1;
            item.label = filters[i].label;
            item.checked = i == w.choose->filter;
            items.push_back(std::move(item));
        }
        const unsigned id = w.id;
        popup.ShowAt(std::move(items), anchor, platform::MonitorRect(w.hwnd), [this, id](int chosen) {
            Win* target = Find(id);
            if (!target || !target->choose || chosen < 1) return;
            target->choose->filter = static_cast<std::size_t>(chosen - 1);
            Tab(*target).focusName.clear();
            Rebuild(*target);
            Paint(*target);
        }, true, false, 10); // ten rows, then it scrolls: a long list never grows with the screen
    }

    // The footer: the name (or the folder being picked), the file type, Cancel and the accept button.
    void DrawFooter(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, Win& w, const ui::ExplorerLayout& l) {
        Chooser& ch = *w.choose;
        const core::ChooseRequest& r = ch.request;
        const auto fillRound = [&](const D2D1_RECT_F& rect, D2D1_COLOR_F color) {
            b->SetColor(color);
            c->FillRoundedRectangle(ui::RoundedRect(rect, 7.0f), b);
        };
        const auto textIn = [&](const std::wstring& t, const D2D1_RECT_F& rect, D2D1_COLOR_F color, DWRITE_TEXT_ALIGNMENT align) {
            b->SetColor(color);
            fontSmall->SetTextAlignment(align);
            c->DrawText(t.c_str(), static_cast<UINT32>(t.size()), fontSmall.Get(), rect, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        const D2D1_COLOR_F field = Alpha(th::TextDim, 0.14f);
        const auto grown = [](const D2D1_RECT_F& rect, float left, float right) {
            return D2D1::RectF(rect.left + left, rect.top, rect.right - right, rect.bottom);
        };

        if (r.kind == core::ChooseKind::Folder) {
            textIn(Path(w), grown(l.chooseName, 4.0f, 0.0f), th::TextDim, DWRITE_TEXT_ALIGNMENT_LEADING);
        } else {
            fillRound(l.chooseName, field);
            const bool focused = w.focus == Focus::Name;
            if (focused || !ch.nameEdit.Text().empty()) {
                DrawEdit(c, b, ch.nameEdit, grown(l.chooseName, 10.0f, 6.0f), fontSmall.Get(), focused);
            } else {
                textIn(r.kind == core::ChooseKind::Save ? Tr(L"File name") : Tr(L"Select a file"), grown(l.chooseName, 10.0f, 6.0f),
                       Alpha(th::TextDim, 0.8f), DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            if (focused) {
                b->SetColor(th::Accent);
                c->DrawRoundedRectangle(ui::RoundedRect(l.chooseName, 7.0f), b, 1.0f);
            }
        }
        if (l.chooseType.right > l.chooseType.left && !r.filters.empty()) {
            fillRound(l.chooseType, field);
            textIn(r.filters[ch.filter].label, grown(l.chooseType, 10.0f, 22.0f), th::Text, DWRITE_TEXT_ALIGNMENT_LEADING);
            b->SetColor(th::TextDim);
            iconFontSmall->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            c->DrawText(L"\uE70D", 1, iconFontSmall.Get(), grown(l.chooseType, l.chooseType.right - l.chooseType.left - 22.0f, 4.0f), b,
                        D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        fillRound(l.chooseCancel, field);
        textIn(Tr(L"Cancel"), l.chooseCancel, th::Text, DWRITE_TEXT_ALIGNMENT_CENTER);
        fillRound(l.chooseOk, Alpha(th::Accent, 0.85f));
        textIn(r.kind == core::ChooseKind::Save ? Tr(L"Save") : r.kind == core::ChooseKind::Folder ? Tr(L"Select") : Tr(L"Open"), l.chooseOk,
               D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // ================================================================ context menus
    // Bruma's own menu at a screen point. `then` runs with the id of the chosen row once the menu has
    // closed, if the window is still there.
    void OpenMenuAt(Win& w, POINT screen, std::vector<MenuItem> items, std::function<void(Win&, int)> then, int maxRows = 0) {
        if (!popupReady) return;
        if (tipReady) tip.Hide();
        const unsigned id = w.id;
        const RECT at{screen.x, screen.y, screen.x, screen.y};
        popup.ShowAt(std::move(items), at, platform::MonitorRect(w.hwnd), [this, id, then = std::move(then)](int chosen) {
            if (Win* target = Find(id)) then(*target, chosen);
        }, false, false, maxRows);
    }

    static MenuItem Row(int id, const wchar_t* label, const wchar_t* glyph, bool enabled = true) {
        MenuItem item;
        item.id = id;
        item.label = label;
        item.glyph = glyph;
        item.enabled = enabled;
        return item;
    }
    static MenuItem Row(int id, const wchar_t* label, const wchar_t* glyph, ExplorerCommand command, bool enabled = true) {
        MenuItem item = Row(id, label, glyph, enabled);
        item.hint = std::wstring(core::InfoFor(command).defaultKeys);
        return item;
    }
    static MenuItem Rule() {
        MenuItem item;
        item.separator = true;
        return item;
    }

    void BinMenu(Win& w, POINT screen) {
        std::vector<MenuItem> items;
        items.push_back(Row(1, Tr(L"Restore"), L"\uE777", w.sel.SelectedCount() > 0));
        items.push_back(Rule());
        items.push_back(Row(2, Tr(L"Empty Recycle Bin"), L"\uE74D", !w.view.empty()));
        items.back().danger = true;
        items.push_back(Row(3, Tr(L"Refresh"), L"\uE72C", ExplorerCommand::Refresh));
        OpenMenuAt(w, screen, std::move(items), [this](Win& win, int chosen) {
            if (chosen == 1) {
                RestoreSelection(win);
            } else if (chosen == 2) {
                const auto r = std::make_shared<platform::OpResult>();
                const HWND owner = win.hwnd;
                Background(win, [=] { *r = platform::EmptyRecycleBin(owner); }, [=](Win& done) {
                    Reload(done, true);
                    if (!r->ok) Note(done, r->error);
                });
            } else if (chosen == 3) {
                Reload(win, true);
            }
        });
    }

    // One row of a context menu and what choosing it does.
    struct Entry {
        MenuItem row;
        std::function<void(Win&)> run;
    };
    using Entries = std::vector<Entry>;

    static Entry RuleEntry() { return Entry{Rule(), nullptr}; }

    // A row that runs one of the explorer's own commands.
    Entry Own(const wchar_t* label, const wchar_t* glyph, ExplorerCommand command, bool enabled = true) {
        return Entry{Row(0, label, glyph, command, enabled), [this, command](Win& w) { Execute(w, command); }};
    }

    static const wchar_t* VerbGlyph(const std::wstring& verb) {
        static const struct { const wchar_t* verb; const wchar_t* glyph; } glyphs[] = {
            {L"open", L"\uE8E5"},  {L"cut", L"\uE8C6"},        {L"copy", L"\uE8C8"},     {L"paste", L"\uE77F"},
            {L"delete", L"\uE74D"}, {L"rename", L"\uE8AC"},     {L"properties", L"\uE946"}, {L"refresh", L"\uE72C"},
            {L"link", L"\uE71B"},   {L"openas", L"\uE7AC"},     {L"print", L"\uE749"},    {L"explore", L"\uE8B7"},
        };
        for (const auto& g : glyphs) {
            if (verb == g.verb) return g.glyph;
        }
        return L"";
    }

    // Shows one level of a context menu in our own popup.
    void ShowEntries(Win& w, POINT screen, std::shared_ptr<Entries> entries) {
        std::vector<MenuItem> rows;
        for (std::size_t i = 0; i < entries->size(); ++i) {
            rows.push_back((*entries)[i].row);
            rows.back().id = static_cast<int>(i) + 1;
        }
        OpenMenuAt(w, screen, std::move(rows), [this, entries](Win& win, int chosen) {
            if (chosen < 1 || chosen > static_cast<int>(entries->size())) return;
            const auto& run = (*entries)[static_cast<std::size_t>(chosen) - 1].run;
            if (run) run(win);
        });
    }

    // What the explorer does itself, whatever the shell would do: ours knows the Recycle Bin, undo and the open window.
    void RunShellEntry(Win& w, const std::shared_ptr<platform::ShellMenu>& shell, POINT screen, unsigned id, const std::wstring& verb) {
        if (verb == L"open") Execute(w, ExplorerCommand::Open);
        else if (verb == L"cut") CopyOrCut(w, true);
        else if (verb == L"copy") CopyOrCut(w, false);
        else if (verb == L"paste") Execute(w, ExplorerCommand::Paste);
        else if (verb == L"delete") DeleteSelection(w, false);
        else if (verb == L"rename") StartRename(w);
        else if (verb == L"refresh") Execute(w, ExplorerCommand::Refresh);
        else shell->Invoke(id, screen.x, screen.y);
    }

    // Adds the shell's entries after ours. A submenu opens as the next level of our popup, with a Back row.
    void AddShell(Entries& out, const std::vector<platform::ShellMenuItem>& items, const std::shared_ptr<platform::ShellMenu>& shell,
                  POINT screen, const std::shared_ptr<Entries>& self, const std::vector<std::wstring>& skip) {
        for (const platform::ShellMenuItem& item : items) {
            if (!item.separator && std::find(skip.begin(), skip.end(), item.verb) != skip.end()) continue;
            Entry entry;
            entry.row.separator = item.separator;
            if (!item.separator) {
                entry.row.label = item.label;
                entry.row.enabled = !item.disabled;
                entry.row.glyph = VerbGlyph(item.verb);
                if (!item.children.empty()) {
                    entry.row.hint = L"\u203A";
                    entry.run = [this, shell, screen, node = &item, parent = std::weak_ptr<Entries>(self)](Win& win) {
                        auto sub = std::make_shared<Entries>();
                        Entry back;
                        back.row.label = Tr(L"Back");
                        back.row.glyph = L"\uE72B";
                        back.run = [this, screen, above = parent.lock()](Win& w2) { ShowEntries(w2, screen, above); };
                        sub->push_back(std::move(back));
                        sub->push_back(RuleEntry());
                        AddShell(*sub, node->children, shell, screen, sub, {});
                        ShowEntries(win, screen, sub);
                    };
                } else {
                    entry.run = [this, shell, screen, id = item.id, verb = item.verb](Win& win) { RunShellEntry(win, shell, screen, id, verb); };
                }
            }
            out.push_back(std::move(entry));
        }
        // A skipped entry can leave two rules side by side or one at an end.
        Entries tidy;
        for (Entry& e : out) {
            if (e.row.separator && (tidy.empty() || tidy.back().row.separator)) continue;
            tidy.push_back(std::move(e));
        }
        while (!tidy.empty() && tidy.back().row.separator) tidy.pop_back();
        out = std::move(tidy);
    }

    // Right click, the menu key or Shift+F10. The rows are ours first (tabs, pinning, copying the path), then
    // everything the shell's own menu holds (Open with, Send to, Properties, and what other programs add), drawn
    // here in our style. What the explorer does by itself (cut, copy, paste, delete, rename) goes through its own
    // commands. On empty space it is the folder's menu the same way.
    void ShowContextMenu(Win& w, POINT screen, bool fromKeyboard) {
        if (w.focus == Focus::Rename) CancelRename(w);
        POINT client = screen;
        ScreenToClient(w.hwnd, &client);
        const float scale = w.dpi / 96.0f;
        const int row = fromKeyboard ? static_cast<int>(w.sel.Focus())
                                     : RowAt(w, static_cast<float>(client.x) / scale, static_cast<float>(client.y) / scale);
        w.focus = Focus::List;
        if (InBin(w)) {
            if (row >= 0 && static_cast<std::size_t>(row) < w.view.size() && !w.sel.IsSelected(static_cast<std::size_t>(row))) w.sel.Click(static_cast<std::size_t>(row));
            return BinMenu(w, screen);
        }
        const bool onItem = row >= 0 && static_cast<std::size_t>(row) < w.view.size() && !Path(w).empty();
        if (!onItem) return BackgroundMenu(w, screen);

        if (!w.sel.IsSelected(static_cast<std::size_t>(row))) w.sel.Click(static_cast<std::size_t>(row)); // as Explorer does
        Paint(w);
        const bool single = w.sel.SelectedCount() == 1;
        const bool folder = single && w.view[static_cast<std::size_t>(row)].dir;
        auto entries = std::make_shared<Entries>();
        if (folder) {
            entries->push_back(Own(Tr(L"Open in new tab"), L"\uE8A7", ExplorerCommand::OpenInNewTab));
            const std::wstring target = JoinPath(Path(w), w.view[static_cast<std::size_t>(row)].name);
            Entry pin{Row(0, core::IsPinned(pins, target) ? Tr(L"Unpin from sidebar") : Tr(L"Pin to sidebar"), L"\uE840"),
                      [this, target](Win&) { TogglePinned(target); }};
            entries->push_back(std::move(pin));
        }
        entries->push_back(Own(Tr(L"Copy path"), L"\uE71B", ExplorerCommand::CopyPath));
        entries->push_back(RuleEntry());
        const auto shell = platform::ShellMenu::Open(w.hwnd, Path(w), SelectedPaths(w), GetKeyState(VK_SHIFT) < 0);
        if (shell) {
            AddShell(*entries, shell->Items(), shell, screen, entries, {L"pintohome", L"pintohomefile", L"copyaspath"});
        } else { // the shell gave no menu: the commands every file has
            entries->push_back(Own(Tr(L"Open"), L"\uE8E5", ExplorerCommand::Open));
            entries->push_back(Own(Tr(L"Cut"), L"\uE8C6", ExplorerCommand::Cut));
            entries->push_back(Own(Tr(L"Copy"), L"\uE8C8", ExplorerCommand::Copy));
            entries->push_back(Own(Tr(L"Rename"), L"\uE8AC", ExplorerCommand::Rename, single));
            entries->push_back(Own(Tr(L"Move to Recycle Bin"), L"\uE74D", ExplorerCommand::Delete));
        }
        ShowEntries(w, screen, entries);
    }

    // A right click on a sidebar row: open it, or pin it / unpin and reorder it.
    void ShowSidebarMenu(Win& w, POINT screen) {
        POINT client = screen;
        ScreenToClient(w.hwnd, &client);
        const float scale = w.dpi / 96.0f;
        const float x = static_cast<float>(client.x) / scale, y = static_cast<float>(client.y) / scale;
        const ui::ExplorerLayout l = Layout(w);
        for (std::size_t i = 0; i < w.side.size(); ++i) {
            if (!w.side[i].glyph || !Inside(SideRowRect(w, l, i), x, y)) continue;
            const SideItem item = w.side[i]; // a pin change rebuilds the list
            if (item.path.empty() || item.path.rfind(L"::", 0) == 0) return; // "This PC" and the bin are not folders to pin
            const std::size_t index = i - 1; // pinned rows follow their header
            std::vector<MenuItem> items;
            items.push_back(Row(1, Tr(L"Open"), L""));
            items.push_back(Row(2, Tr(L"Open in new tab"), L""));
            items.push_back(Rule());
            if (item.pinned) {
                items.push_back(Row(3, Tr(L"Unpin from sidebar"), L""));
                items.push_back(Row(4, Tr(L"Move up"), L"", index > 0));
                items.push_back(Row(5, Tr(L"Move down"), L"", index + 1 < pins.size()));
            } else {
                items.push_back(Row(3, Tr(L"Pin to sidebar"), L""));
            }
            OpenMenuAt(w, screen, std::move(items), [this, item, index](Win& win, int chosen) {
                if (chosen == 1) GoTo(win, item.path);
                else if (chosen == 2) {
                    win.tabs.Open(item.path);
                    SwitchedTab(win);
                } else if (chosen == 3) TogglePinned(item.path);
                else if (chosen == 4) ChangePins([&](core::Pins& list) { core::MovePin(list, index, -1); });
                else if (chosen == 5) ChangePins([&](core::Pins& list) { core::MovePin(list, index, 1); });
            });
            return;
        }
    }

    void BackgroundMenu(Win& w, POINT screen) {
        const bool inFolder = !Path(w).empty();
        const bool filesOnClipboard = IsClipboardFormatAvailable(CF_HDROP) != 0;
        auto entries = std::make_shared<Entries>();
        entries->push_back(Own(Tr(L"New folder"), L"\uE8F4", ExplorerCommand::NewFolder, inFolder));
        entries->push_back(Own(Tr(L"New file"), L"\uE7C3", ExplorerCommand::NewFile, inFolder));
        entries->push_back(RuleEntry());
        entries->push_back(Own(Tr(L"Paste"), L"\uE77F", ExplorerCommand::Paste, inFolder && filesOnClipboard));
        entries->push_back(Own(Tr(L"Refresh"), L"\uE72C", ExplorerCommand::Refresh));
        entries->push_back(Own(Tr(L"Select all"), L"\uE8B3", ExplorerCommand::SelectAll));
        entries->push_back(Own(Tr(L"Copy path"), L"\uE71B", ExplorerCommand::CopyPath, inFolder));
        const std::wstring here = Path(w);
        Entry pin{Row(0, core::IsPinned(pins, here) ? Tr(L"Unpin this folder") : Tr(L"Pin this folder"), L"\uE840", inFolder),
                  [this, here](Win&) { TogglePinned(here); }};
        entries->push_back(std::move(pin));
        if (inFolder) {
            if (const auto shell = platform::ShellMenu::Open(w.hwnd, here, {}, GetKeyState(VK_SHIFT) < 0)) {
                entries->push_back(RuleEntry());
                // What the browser has its own versions of, or cannot do without Explorer's view, is left out.
                AddShell(*entries, shell->Items(), shell, screen, entries,
                         {L"paste", L"refresh", L"undo", L"redo", L"groupby", L"pintohome", L"pintohomefile", L"viewcustomwizard", L"windows.share"});
            }
        }
        ShowEntries(w, screen, entries);
    }

    // The options button: tabs and windows, what to show, and ways out to the console and Windows Explorer.
    void ShowOptionsMenu(Win& w) {
        if (!popupReady || popup.Visible()) return;
        if (tipReady) tip.Hide();
        const ui::ExplorerLayout l = Layout(w);
        const float scale = w.dpi / 96.0f;
        POINT origin{0, 0};
        ClientToScreen(w.hwnd, &origin);
        const RECT anchor{origin.x + static_cast<LONG>(l.menu.left * scale), origin.y + static_cast<LONG>(l.menu.top * scale),
                          origin.x + static_cast<LONG>(l.menu.right * scale), origin.y + static_cast<LONG>(l.menu.bottom * scale)};
        const bool here = !Path(w).empty() && !InBin(w);
        const auto row = [&](int id, ExplorerCommand command, const wchar_t* glyph, bool checked = false, bool enabled = true) {
            MenuItem item = Row(id, Tr(core::InfoFor(command).label.data()), glyph, command, enabled);
            item.checked = checked;
            return item;
        };
        std::vector<MenuItem> items;
        items.push_back(row(1, ExplorerCommand::NewTab, L"\uE710"));
        items.push_back(row(2, ExplorerCommand::CloseTab, L"\uE711"));
        items.push_back(row(3, ExplorerCommand::NewWindow, L"\uE8A7"));
        items.push_back(Rule());
        items.push_back(row(4, ExplorerCommand::ToggleExtensions, L"\uE8A5", showExtensions));
        items.push_back(row(5, ExplorerCommand::ToggleHidden, L"\uE7B3", Tab(w).showHidden));
        items.push_back(row(6, ExplorerCommand::ToggleSystemFiles, L"\uE713", showSystem));
        items.push_back(Rule());
        items.push_back(row(7, ExplorerCommand::OpenConsole, L"\uE756", false, here));
        items.push_back(row(8, ExplorerCommand::OpenInWindowsExplorer, L"\uE838"));
        const unsigned id = w.id;
        popup.ShowAt(std::move(items), anchor, platform::MonitorRect(w.hwnd), [this, id](int chosen) {
            static const ExplorerCommand commands[] = {ExplorerCommand::NewTab,           ExplorerCommand::CloseTab,
                                                       ExplorerCommand::NewWindow,        ExplorerCommand::ToggleExtensions,
                                                       ExplorerCommand::ToggleHidden,     ExplorerCommand::ToggleSystemFiles,
                                                       ExplorerCommand::OpenConsole,      ExplorerCommand::OpenInWindowsExplorer};
            Win* target = Find(id);
            if (target && chosen >= 1 && chosen <= 8) Execute(*target, commands[chosen - 1]);
        }, false, true);
    }

    // The view button: a menu in Bruma's own style, one glyph per view, the current one ticked.
    void ShowViewMenu(Win& w) {
        if (!popupReady || popup.Visible()) return;
        if (tipReady) tip.Hide();
        const ui::ExplorerLayout l = Layout(w);
        const float scale = w.dpi / 96.0f;
        POINT origin{0, 0};
        ClientToScreen(w.hwnd, &origin);
        const RECT anchor{origin.x + static_cast<LONG>(l.view.left * scale), origin.y + static_cast<LONG>(l.view.top * scale),
                          origin.x + static_cast<LONG>(l.view.right * scale), origin.y + static_cast<LONG>(l.view.bottom * scale)};
        const core::ViewMode now = Tab(w).view;
        std::vector<MenuItem> items;
        const auto add = [&](int id, core::ViewMode mode, ExplorerCommand command) {
            MenuItem item;
            item.id = id;
            item.label = ViewName(mode);
            item.glyph = ViewGlyph(mode);
            item.checked = now == mode;
            item.hint = std::wstring(core::InfoFor(command).defaultKeys);
            items.push_back(std::move(item));
        };
        add(1, core::ViewMode::Details, ExplorerCommand::ViewDetails);
        add(2, core::ViewMode::Grid, ExplorerCommand::ViewGrid);
        add(3, core::ViewMode::GridLarge, ExplorerCommand::ViewGridLarge);
        add(4, core::ViewMode::GridXL, ExplorerCommand::ViewGridXL);
        add(5, core::ViewMode::Carousel, ExplorerCommand::ViewCarousel);
        const unsigned id = w.id;
        popup.ShowAt(std::move(items), anchor, platform::MonitorRect(w.hwnd), [this, id](int chosen) {
            static const ExplorerCommand commands[] = {ExplorerCommand::ViewDetails, ExplorerCommand::ViewGrid, ExplorerCommand::ViewGridLarge,
                                                       ExplorerCommand::ViewGridXL, ExplorerCommand::ViewCarousel};
            Win* target = Find(id);
            if (target && chosen >= 1 && chosen <= 5) Execute(*target, commands[chosen - 1]);
        }, true);
    }

    // What the pointer is resting on, if it has a name worth showing: text, its hotkey, and the control's
    // rectangle (DIPs, client space).
    struct Tip {
        std::wstring text, hint;
        D2D1_RECT_F rect{};
    };
    Tip TipAt(Win& w, float x, float y) {
        const ui::ExplorerLayout l = Layout(w);
        const auto cmd = [&](const D2D1_RECT_F& r, const wchar_t* text, ExplorerCommand c) {
            return Tip{text, std::wstring(core::InfoFor(c).defaultKeys), r};
        };
        if (Inside(l.back, x, y)) return cmd(l.back, Tr(L"Back"), ExplorerCommand::Back);
        if (Inside(l.forward, x, y)) return cmd(l.forward, Tr(L"Forward"), ExplorerCommand::Forward);
        if (Inside(l.up, x, y)) return cmd(l.up, Tr(L"Go to parent folder"), ExplorerCommand::Up);
        if (Inside(l.menu, x, y)) return cmd(l.menu, Tr(L"Options"), ExplorerCommand::ShowMenu);
        if (Inside(l.view, x, y)) return {Tr(L"Change view"), L"", l.view};
        if (l.filterShown && Inside(l.filter, x, y)) return cmd(l.filter, Tr(L"Filter this folder"), ExplorerCommand::FocusFilter);
        if (l.filterShown && Inside(l.counts, x, y)) {
            const float mid = (l.counts.left + l.counts.right) * 0.5f;
            return x < mid ? Tip{Tr(L"Folders (selected / total)"), L"", D2D1::RectF(l.counts.left, l.counts.top, mid, l.counts.bottom)}
                           : Tip{Tr(L"Files (selected / total)"), L"", D2D1::RectF(mid, l.counts.top, l.counts.right, l.counts.bottom)};
        }
        if (Inside(l.address, x, y) && w.focus != Focus::Address) return cmd(l.address, Tr(L"Edit address"), ExplorerCommand::FocusAddress);
        if (Inside(l.minimize, x, y)) return {Tr(L"Minimize"), L"", l.minimize};
        if (Inside(l.maximize, x, y)) return {IsZoomed(w.hwnd) ? Tr(L"Restore") : Tr(L"Maximize"), L"", l.maximize};
        if (Inside(l.closeBtn, x, y)) return {Tr(L"Close"), L"Alt+F4", l.closeBtn};
        if (Inside(l.header, x, y) && !core::IsIconView(Tab(w).view)) {
            const D2D1_RECT_F box = D2D1::RectF(l.header.left, l.header.top, l.header.left + 38.0f, l.header.bottom);
            if (Inside(box, x, y)) {
                const bool all = !w.view.empty() && w.sel.SelectedCount() >= w.view.size();
                return cmd(box, all ? Tr(L"Clear selection") : Tr(L"Select all"), ExplorerCommand::SelectAll);
            }
            const ui::DetailColumns cols = ui::ComputeDetailColumns(l.list.right - l.list.left - kGutterDip);
            float edge = l.header.left;
            const auto column = [&](float width, const wchar_t* text, ExplorerCommand c) -> Tip {
                const D2D1_RECT_F r = D2D1::RectF(edge, l.header.top, edge + width, l.header.bottom);
                edge += width;
                return Inside(r, x, y) ? cmd(r, text, c) : Tip{};
            };
            Tip t = column(cols.name, Tr(L"Sort by name"), ExplorerCommand::SortByName);
            const Tip m = column(cols.modified, Tr(L"Sort by date"), ExplorerCommand::SortByDate);
            const Tip ty = column(cols.type, Tr(L"Sort by type"), ExplorerCommand::SortByType);
            const Tip sz = column(cols.size, Tr(L"Sort by size"), ExplorerCommand::SortBySize);
            for (const Tip* c : {&m, &ty, &sz}) {
                if (t.text.empty()) t = *c;
            }
            return t;
        }
        if (l.sidebarShown && Inside(l.sidebar, x, y)) {
            for (std::size_t i = 0; i < w.side.size(); ++i) {
                const D2D1_RECT_F r = SideRowRect(w, l, i);
                if (w.side[i].glyph && Inside(r, x, y) && w.side[i].path.rfind(L"::", 0) != 0) return {w.side[i].path, L"", r};
            }
        }
        return {};
    }

    void UpdateTip(Win& w, float x, float y) {
        if (!tipReady) return;
        const Tip t = TipAt(w, x, y);
        const float scale = w.dpi / 96.0f;
        POINT origin{0, 0};
        ClientToScreen(w.hwnd, &origin);
        const RECT screen{origin.x + static_cast<LONG>(t.rect.left * scale), origin.y + static_cast<LONG>(t.rect.top * scale),
                          origin.x + static_cast<LONG>(t.rect.right * scale), origin.y + static_cast<LONG>(t.rect.bottom * scale)};
        tip.Hover(t.text, t.hint, screen);
    }

    // ================================================================ drag and drop
    struct DropAim {
        std::wstring folder; // where dropped files would go
        int row = -1;        // the folder row under the pointer, -1 when it is the open folder
    };

    // A folder row under the pointer takes the files, else the open folder does. A row that is itself
    // being dragged cannot take its own contents.
    DropAim DropAimAt(Win& w, platform::DropPoint at, const std::vector<std::wstring>& dragged) {
        DropAim aim{Path(w), -1};
        POINT p{at.x, at.y};
        ScreenToClient(w.hwnd, &p);
        const float scale = w.dpi / 96.0f;
        const int row = RowAt(w, static_cast<float>(p.x) / scale, static_cast<float>(p.y) / scale);
        if (row >= 0 && static_cast<std::size_t>(row) < w.view.size() && w.view[row].dir && !aim.folder.empty()) {
            const std::wstring candidate = JoinPath(aim.folder, w.view[row].name);
            const bool isDragged = std::any_of(dragged.begin(), dragged.end(),
                                               [&](const std::wstring& d) { return _wcsicmp(d.c_str(), candidate.c_str()) == 0; });
            if (!isDragged) {
                aim.folder = candidate;
                aim.row = row;
            }
        }
        return aim;
    }

    // Folders dropped on the sidebar are pinned, not copied or moved: where in the pins they go, or none when the
    // drop is elsewhere or holds a file.
    std::optional<std::size_t> SidebarDropAt(Win& w, const std::vector<std::wstring>& paths, platform::DropPoint at) {
        const ui::ExplorerLayout l = Layout(w);
        POINT p{at.x, at.y};
        ScreenToClient(w.hwnd, &p);
        const float scale = w.dpi / 96.0f;
        const float x = static_cast<float>(p.x) / scale, y = static_cast<float>(p.y) / scale;
        if (!l.sidebarShown || !Inside(l.sidebar, x, y)) return std::nullopt;
        if (paths.empty() || !std::all_of(paths.begin(), paths.end(), IsFolder)) return std::nullopt;
        for (std::size_t i = 0; i < w.side.size(); ++i) {
            if (w.side[i].pinned && Inside(SideRowRect(w, l, i), x, y)) return i - 1; // before the row it is dropped on
        }
        return pins.size();
    }

    unsigned long OnDropOver(unsigned id, const std::vector<std::wstring>& paths, platform::DropPoint at, unsigned long keys,
                             unsigned long allowed) {
        Win* w = Find(id);
        if (w && SidebarDropAt(*w, paths, at)) {
            // Never "move": the program that dragged them would delete them.
            return (allowed & platform::kDropLink) ? platform::kDropLink : platform::kDropCopy;
        }
        if (!w || w->busy || Virtual(*w) || paths.empty()) return 0; // "This PC" and the bin take nothing
        const DropAim aim = DropAimAt(*w, at, paths);
        const float scale = w->dpi / 96.0f;
        POINT p{at.x, at.y};
        ScreenToClient(w->hwnd, &p);
        const ui::ExplorerLayout l = Layout(*w);
        const float px = static_cast<float>(p.x) / scale, py = static_cast<float>(p.y) / scale;
        if (Inside(l.list, px, py)) { // near an edge the list scrolls, so a folder out of sight can be reached
            core::ExplorerTab& tab = Tab(*w);
            if (py < l.list.top + 24.0f) tab.scroll = ui::ClampScroll(Metrics(*w), tab.scroll - 16.0f);
            else if (py > l.list.bottom - 24.0f) tab.scroll = ui::ClampScroll(Metrics(*w), tab.scroll + 16.0f);
        }
        w->dropFolder = aim.folder; // fixed now: opening the folder below reloads the list the row was found in
        const ULONGLONG now = GetTickCount64();
        if (aim.row != w->dropRow) {
            w->dropRow = aim.row;
            w->dropSince = now;
        } else if (aim.row >= 0 && now - w->dropSince > 800) { // resting on a folder opens it
            w->dropRow = -1;
            GoTo(*w, aim.folder);
        }
        Paint(*w);

        const core::DropOp op = core::ChooseDropOp((keys & platform::kKeyCtrl) != 0, (keys & platform::kKeyShift) != 0,
                                                   core::SameVolume(paths.front(), aim.folder), (allowed & platform::kDropCopy) != 0,
                                                   (allowed & platform::kDropMove) != 0);
        if (op == core::DropOp::None) return 0;
        if (op == core::DropOp::Move) { // moving into the folder they are already in does nothing: say no
            const bool allHere = std::all_of(paths.begin(), paths.end(), [&](const std::wstring& s) {
                return _wcsicmp(core::ParentPath(s).c_str(), aim.folder.c_str()) == 0;
            });
            if (allHere) return 0;
        }
        return op == core::DropOp::Move ? platform::kDropMove : platform::kDropCopy;
    }

    struct DropJob {
        std::vector<std::wstring> paths;
        bool cut = false;
        std::wstring folder;
    };

    static bool FromTempFolder(const std::vector<std::wstring>& paths) {
        wchar_t temp[MAX_PATH + 2] = {};
        const DWORD n = GetTempPathW(MAX_PATH, temp);
        if (n == 0) return false;
        std::wstring prefix(temp, n);
        wchar_t longTemp[MAX_PATH + 2] = {};
        if (GetLongPathNameW(temp, longTemp, MAX_PATH)) prefix = longTemp; // the temp folder is often given in its 8.3 form
        if (prefix.back() != L'\\') prefix += L'\\';
        for (const std::wstring& p : paths) {
            if (p.size() > prefix.size() && _wcsnicmp(p.c_str(), prefix.c_str(), prefix.size()) == 0) return true;
        }
        return false;
    }

    void OnDropped(unsigned id, const std::vector<std::wstring>& paths, platform::DropPoint at, unsigned long effect) {
        Win* w = Find(id);
        if (!w) return;
        if (const std::optional<std::size_t> pinAt = SidebarDropAt(*w, paths, at)) {
            w->dropRow = -1;
            PinFolders(paths, *pinAt);
            return;
        }
        const std::wstring folder = w->dropFolder.empty() ? DropAimAt(*w, at, paths).folder : w->dropFolder;
        w->dropRow = -1;
        // An archiver (WinRAR, 7-Zip) hands over temporary files and deletes them as soon as the drop
        // returns, so those are copied right here. Anything else starts after the drop returns, so a
        // conflict question does not run inside the source's drag loop.
        if (!w->busy && FromTempFolder(paths)) {
            Transfer(*w, paths, effect == platform::kDropMove, folder, false);
            return;
        }
        auto* job = new DropJob{paths, effect == platform::kDropMove, folder};
        if (!PostMessageW(w->hwnd, kWmDrop, 0, reinterpret_cast<LPARAM>(job))) delete job;
        Paint(*w);
    }

    void OnDropLeave(unsigned id) {
        Win* w = Find(id);
        if (!w || w->dropRow < 0) return;
        w->dropRow = -1;
        Paint(*w);
    }

    void StartDrag(Win& w) {
        const std::vector<std::wstring> paths = SelectedPaths(w);
        if (paths.empty()) return;
        w.dragging = true;
        platform::StartFileDrag(w.hwnd, paths);
        w.dragging = false; // closing was refused meanwhile, so `w` is still here
        w.dropRow = -1;
        Reload(w, true); // whatever a target did to the files shows now
    }

    // ================================================================ input
    void ListKey(Win& w, WPARAM key, bool shift) {
        if (Tab(w).view == core::ViewMode::Carousel) { // one item at a time, along a line
            shift = false;
            if (key == VK_UP) key = VK_LEFT;
            else if (key == VK_DOWN) key = VK_RIGHT;
        }
        const ui::ListMetrics metrics = Metrics(w);
        const long page = ui::PageStep(metrics);
        const long step = metrics.columns; // a row in a grid, one cell in the list
        switch (key) {
        case VK_LEFT:
            if (step > 1 || Tab(w).view == core::ViewMode::Carousel) w.sel.Move(-1, shift);
            break;
        case VK_RIGHT:
            if (step > 1 || Tab(w).view == core::ViewMode::Carousel) w.sel.Move(1, shift);
            break;
        case VK_DOWN: w.sel.Move(step, shift); break;
        case VK_UP: w.sel.Move(-step, shift); break;
        case VK_NEXT: w.sel.Move(page, shift); break;
        case VK_PRIOR: w.sel.Move(-page, shift); break;
        case VK_HOME: w.sel.MoveTo(0, shift); break;
        case VK_END: w.sel.MoveTo(w.view.empty() ? 0 : w.view.size() - 1, shift); break;
        case VK_BACK: GoUp(w); return;
        default: return;
        }
        Reveal(w);
        Paint(w);
    }

    // The keys of a text field. Returns true when the key was used.
    bool EditKey(HWND owner, core::TextEdit& edit, WPARAM key, bool ctrl, bool shift, bool& changed) {
        changed = false;
        switch (key) {
        case VK_LEFT: edit.Left(ctrl, shift); return true;
        case VK_RIGHT: edit.Right(ctrl, shift); return true;
        case VK_HOME: edit.Home(shift); return true;
        case VK_END: edit.End(shift); return true;
        case VK_BACK: edit.Backspace(ctrl); changed = true; return true;
        case VK_DELETE: edit.Delete(ctrl); changed = true; return true;
        case 'A':
            if (!ctrl) return false;
            edit.SelectAll();
            return true;
        case 'C':
        case 'X':
            if (!ctrl) return false;
            if (edit.HasSelection()) platform::SetClipboardText(owner, edit.Selected());
            if (key == 'X' && edit.HasSelection()) {
                edit.Insert(L"");
                changed = true;
            }
            return true;
        case 'V':
            if (!ctrl) return false;
            edit.Insert(ClipboardText());
            changed = true;
            return true;
        default: return false;
        }
    }

    void FilterChanged(Win& w) {
        Tab(w).filter = w.filterEdit.Text();
        Tab(w).focusName.clear();
        Rebuild(w);
    }

    LRESULT OnKeyDown(Win& w, WPARAM key) {
        if (w.busy) return 0;
        // A modifier or lock key on its own says nothing: the message stays until a real key.
        if (key != VK_CONTROL && key != VK_SHIFT && key != VK_MENU && key != VK_NUMLOCK && key != VK_CAPITAL && key != VK_SCROLL) w.note.clear();
        const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;

        if (w.focus == Focus::List && (key == VK_APPS || (key == VK_F10 && shift && !ctrl && !alt))) {
            SendMessageW(w.hwnd, WM_CONTEXTMENU, reinterpret_cast<WPARAM>(w.hwnd), MAKELPARAM(0xFFFF, 0xFFFF)); // (-1, -1): beside the focused row
            return 0;
        }
        if (w.focus != Focus::List) {
            core::TextEdit& edit = FieldEdit(w);
            bool changed = false;
            if (!alt && EditKey(w.hwnd, edit, key, ctrl, shift, changed)) {
                if (changed && w.focus == Focus::Filter) FilterChanged(w);
                Paint(w);
                return 0;
            }
            if (key == VK_RETURN && !ctrl) {
                if (w.focus == Focus::Address) {
                    CommitAddress(w);
                } else if (w.focus == Focus::Rename) {
                    CommitRename(w);
                } else if (w.focus == Focus::Name) {
                    ChooseAccept(w);
                } else {
                    w.focus = Focus::List;
                    Paint(w);
                }
                return 0;
            }
            if (key == VK_DOWN && w.focus == Focus::Filter) {
                w.focus = Focus::List;
                Paint(w);
                return 0;
            }
        }

        std::wstring chord;
        if (ctrl) chord += L"Ctrl+";
        if (shift) chord += L"Shift+";
        if (alt) chord += L"Alt+";
        const std::wstring name = KeyName(key);
        if (!name.empty()) {
            const core::CommandInfo* info = core::FindByKeys(chord + name);
            // Plain keys stay with a text field while it has the focus, except Esc.
            const bool fieldOwnsKey = w.focus != Focus::List && !ctrl && !alt && info && info->id != ExplorerCommand::ClearFilter;
            if (info && !fieldOwnsKey) {
                Execute(w, info->id); // may close the window: `w` is gone afterwards
                return 0;
            }
        }
        if (w.focus == Focus::List && !ctrl && !alt) ListKey(w, key, shift);
        return 0;
    }

    void OnChar(Win& w, wchar_t ch) {
        if (w.busy) return;
        if (ch < 32 || ch == 127 || GetKeyState(VK_CONTROL) < 0) return;
        if (w.focus == Focus::List) {
            w.ahead.Type(ch, GetTickCount64());
            const long hit = w.ahead.Find(w.view, w.sel.Focus());
            if (hit >= 0) {
                w.sel.Click(static_cast<std::size_t>(hit));
                Reveal(w);
                Paint(w);
            }
            return;
        }
        core::TextEdit& edit = FieldEdit(w);
        edit.Insert(std::wstring(1, ch));
        if (w.focus == Focus::Filter) FilterChanged(w);
        Paint(w);
    }

    float GridInset(Win& w) { return core::IsIconView(Tab(w).view) ? 6.0f : 0.0f; }

    // The scrollbar thumb in window DIPs, or an empty rect when the list fits.
    D2D1_RECT_F ThumbRect(Win& w, const ui::ExplorerLayout& l) {
        const ui::Thumb t = ui::ScrollThumb(Metrics(w), Tab(w).scroll);
        if (t.height <= 0) return D2D1::RectF(0, 0, 0, 0);
        return D2D1::RectF(l.list.right - 14.0f, l.list.top + t.top, l.list.right, l.list.top + t.top + t.height);
    }

    // The rubber band follows the pointer: the cells between its start and here are selected.
    // The character boundary of the address text nearest to a pointer position.
    std::size_t AddressIndexAt(Win& w, const ui::ExplorerLayout& l, float x) {
        const std::wstring& text = w.addressEdit.Text();
        const float want = x - (l.address.left + 12.0f);
        std::size_t best = 0;
        float bestGap = std::abs(want);
        for (std::size_t i = 1; i <= text.size(); ++i) {
            const float gap = std::abs(TextWidth(text.substr(0, i), font.Get()) - want);
            if (gap < bestGap) { bestGap = gap; best = i; }
        }
        return best;
    }

    void DragTo(Win& w, float x, float y) {
        const ui::ExplorerLayout l = Layout(w);
        if (w.drag == Win::Drag::Address) {
            w.addressEdit.SelectRange(w.addressAnchor, AddressIndexAt(w, l, x));
            Paint(w);
            return;
        }
        if (w.drag == Win::Drag::Thumb) {
            core::ExplorerTab& tab = Tab(w);
            tab.scroll = ui::ScrollFromThumb(Metrics(w), y - l.list.top - w.thumbGrab);
            Paint(w);
        } else if (w.drag == Win::Drag::Band) {
            const float bottom = l.list.bottom - l.list.top;
            core::ExplorerTab& tab = Tab(w);
            // Near an edge the list scrolls under the pointer, so the band can reach what is off screen.
            if (y < l.list.top + 8.0f) tab.scroll = ui::ClampScroll(Metrics(w), tab.scroll - 16.0f);
            else if (y > l.list.bottom - 8.0f) tab.scroll = ui::ClampScroll(Metrics(w), tab.scroll + 16.0f);
            w.bandNowX = x - l.list.left - GridInset(w);
            w.bandNowY = std::clamp(y - l.list.top, 0.0f, bottom) + tab.scroll;
            w.sel.BandRows(ui::CellsInRect(Metrics(w), w.bandX, w.bandY, w.bandNowX, w.bandNowY));
            Paint(w);
        } else if (w.drag == Win::Drag::Tab) {
            const std::vector<Chip> chips = TabChips(w, l);
            for (std::size_t i = 0; i < chips.size(); ++i) {
                if (i != w.dragTab && x >= chips[i].rect.left && x < chips[i].rect.right) {
                    w.tabs.Move(w.dragTab, i);
                    w.dragTab = i;
                    Paint(w);
                    break;
                }
            }
        }
    }

    int RowAt(Win& w, float x, float y) {
        const ui::ExplorerLayout l = Layout(w);
        if (!Inside(l.list, x, y)) return -1;
        return static_cast<int>(ui::HitCell(Metrics(w), x - l.list.left - GridInset(w), y - l.list.top, Tab(w).scroll));
    }

    void OnMouseDown(Win& w, float x, float y, bool doubleClick, bool middle) {
        if (w.busy) return;
        w.note.clear();
        w.press = Win::Press{};
        if (w.focus == Focus::Rename) CommitRename(w); // a click elsewhere finishes the edit, as in Explorer
        if (w.busy) return;
        if (!middle) {
            const ui::ExplorerLayout cl = Layout(w);
            if (Inside(cl.minimize, x, y)) return void(ShowWindow(w.hwnd, SW_MINIMIZE));
            if (Inside(cl.maximize, x, y)) return void(ShowWindow(w.hwnd, IsZoomed(w.hwnd) ? SW_RESTORE : SW_MAXIMIZE));
            if (Inside(cl.closeBtn, x, y)) return void(PostMessageW(w.hwnd, WM_CLOSE, 0, 0));
        }
        const ui::ExplorerLayout l = Layout(w);
        SetFocus(w.hwnd);

        if (w.choose && !middle && Inside(l.footer, x, y)) {
            if (Inside(l.chooseCancel, x, y)) return void(CloseChooser(w));
            if (Inside(l.chooseOk, x, y)) return ChooseAccept(w);
            if (l.chooseType.right > l.chooseType.left && Inside(l.chooseType, x, y)) return ShowTypeMenu(w);
            if (w.choose->request.kind != core::ChooseKind::Folder && Inside(l.chooseName, x, y)) {
                w.focus = Focus::Name;
                Paint(w);
            }
            return;
        }

        if (Inside(l.tabs, x, y)) {
            const std::vector<Chip> chips = TabChips(w, l);
            for (std::size_t i = 0; i < chips.size(); ++i) {
                if (!Inside(chips[i].rect, x, y)) continue;
                if (middle || (w.tabs.Count() > 1 && Inside(chips[i].close, x, y))) {
                    if (w.tabs.Close(i)) SwitchedTab(w);
                } else {
                    if (i != w.tabs.ActiveIndex()) {
                        w.tabs.Activate(i);
                        SwitchedTab(w);
                    }
                    w.drag = Win::Drag::Tab;
                    w.dragTab = i;
                    SetCapture(w.hwnd);
                }
                return;
            }
            if (Inside(PlusButton(w, l), x, y)) Execute(w, ExplorerCommand::NewTab);
            return;
        }
        if (middle) return;
        if (Inside(l.back, x, y)) return Execute(w, ExplorerCommand::Back);
        if (Inside(l.forward, x, y)) return Execute(w, ExplorerCommand::Forward);
        if (Inside(l.up, x, y)) return Execute(w, ExplorerCommand::Up);
        if (Inside(l.menu, x, y)) return ShowOptionsMenu(w);
        if (Inside(l.address, x, y) && w.focus == Focus::Address) { // the field is being edited: the mouse selects its text
            if (doubleClick) {
                w.addressEdit.SelectAll();
            } else {
                w.addressAnchor = AddressIndexAt(w, l, x);
                w.addressEdit.SelectRange(w.addressAnchor, w.addressAnchor);
                w.drag = Win::Drag::Address;
                SetCapture(w.hwnd);
            }
            Paint(w);
            return;
        }
        if (Inside(l.address, x, y) && w.focus != Focus::Address) {
            for (const Crumb& crumb : Crumbs(w, l.address)) {
                if (Inside(crumb.rect, x, y)) return GoTo(w, crumb.path);
            }
            return Execute(w, ExplorerCommand::FocusAddress);
        }
        if (Inside(l.view, x, y)) return ShowViewMenu(w);
        if (l.filterShown && Inside(l.filter, x, y)) return Execute(w, ExplorerCommand::FocusFilter);
        if (l.sidebarShown && Inside(l.sidebar, x, y)) {
            for (std::size_t i = 0; i < w.side.size(); ++i) {
                if (!Inside(SideRowRect(w, l, i), x, y)) continue;
                if (w.side[i].fold) { // fold or unfold the pinned folders
                    pinsFolded = !pinsFolded;
                    for (auto& win : windows) {
                        BuildSidebar(*win);
                        Paint(*win);
                    }
                    return;
                }
                if (w.side[i].glyph) return GoTo(w, w.side[i].path);
            }
            return;
        }
        if (Inside(l.header, x, y)) {
            if (core::IsIconView(Tab(w).view)) return;
            if (x < l.header.left + 38.0f) { // the select-all box
                w.focus = Focus::List;
                if (!w.view.empty() && w.sel.SelectedCount() >= w.view.size()) w.sel.Clear(); else w.sel.SelectAll();
                return Paint(w);
            }
            const ui::DetailColumns cols = ui::ComputeDetailColumns(l.list.right - l.list.left - kGutterDip);
            float edge = l.header.left + cols.name;
            if (x < edge) return SetSort(w, core::SortKey::Name);
            edge += cols.modified;
            if (cols.modified > 0 && x < edge) return SetSort(w, core::SortKey::Modified);
            edge += cols.type;
            if (cols.type > 0 && x < edge) return SetSort(w, core::SortKey::Type);
            if (cols.size > 0) SetSort(w, core::SortKey::Size);
            return;
        }
        w.focus = Focus::List;
        if (Tab(w).view == core::ViewMode::Carousel && Inside(l.cover, x, y)) { // a click on a cover picks it
            for (const Cover& cover : CoversFor(w, l)) {
                if (!Inside(cover.box, x, y)) continue;
                w.sel.Click(cover.index);
                Reveal(w);
                if (doubleClick) return OpenEntry(w, cover.index, false);
                return Paint(w);
            }
            return;
        }
        const D2D1_RECT_F thumb = ThumbRect(w, l);
        if (thumb.bottom > thumb.top && x >= thumb.left && Inside(l.list, x, y)) {
            if (y < thumb.top || y > thumb.bottom) { // the track: the thumb jumps to the click
                core::ExplorerTab& tab = Tab(w);
                tab.scroll = ui::ScrollFromThumb(Metrics(w), y - l.list.top - (thumb.bottom - thumb.top) * 0.5f);
                w.thumbGrab = (thumb.bottom - thumb.top) * 0.5f;
            } else {
                w.thumbGrab = y - thumb.top;
            }
            w.drag = Win::Drag::Thumb;
            SetCapture(w.hwnd);
            return Paint(w);
        }
        const int row = RowAt(w, x, y);
        if (row < 0) {
            const bool additive = GetKeyState(VK_CONTROL) < 0;
            if (!additive) w.sel.Clear();
            if (Inside(l.list, x, y) && !doubleClick) {
                w.sel.BeginBand(additive);
                w.bandX = w.bandNowX = x - l.list.left - GridInset(w);
                w.bandY = w.bandNowY = y - l.list.top + Tab(w).scroll;
                w.drag = Win::Drag::Band;
                SetCapture(w.hwnd);
            }
        } else if (doubleClick) {
            return OpenEntry(w, static_cast<std::size_t>(row), false);
        } else if (GetKeyState(VK_SHIFT) < 0) {
            w.sel.Extend(static_cast<std::size_t>(row));
        } else if (GetKeyState(VK_CONTROL) < 0) {
            w.sel.Toggle(static_cast<std::size_t>(row));
        } else if (w.sel.IsSelected(static_cast<std::size_t>(row)) && w.sel.SelectedCount() > 1) {
            w.press.clickOnUp = true; // the selection stays so it can be dragged; a click without a drag narrows it
        } else {
            w.sel.Click(static_cast<std::size_t>(row));
        }
        if (row >= 0 && !doubleClick) {
            w.press.active = true;
            w.press.row = row;
            w.press.x = x;
            w.press.y = y;
        }
        Paint(w);
    }

    LRESULT OnWindow(Win& w, UINT message, WPARAM wParam, LPARAM lParam) {
        const float scale = w.dpi / 96.0f;
        switch (message) {
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN: case WM_KEYDOWN: case WM_MOUSEWHEEL: case WM_KILLFOCUS:
            if (tipReady) tip.Hide();
            break;
        default: break;
        }
        switch (message) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint;
            BeginPaint(w.hwnd, &paint);
            EndPaint(w.hwnd, &paint);
            Paint(w);
            return 0;
        }
        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                core::ExplorerTab& tab = Tab(w);
                tab.scroll = ui::ClampScroll(Metrics(w), tab.scroll);
                Paint(w);
            }
            return 0;
        case WM_DPICHANGED: {
            w.dpi = static_cast<float>(HIWORD(wParam));
            const RECT* r = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(w.hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            w.surface.Detach(device);
            Paint(w);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
            info->ptMinTrackSize.x = static_cast<LONG>(480 * scale);
            info->ptMinTrackSize.y = static_cast<LONG>(320 * scale);
            // Maximised means the work area: the screen minus the bar above and the Dock below (a popup window
            // would otherwise take the whole monitor and slide under both).
            MONITORINFO monitor{sizeof(monitor)};
            if (GetMonitorInfoW(MonitorFromWindow(w.hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                info->ptMaxPosition = {monitor.rcWork.left - monitor.rcMonitor.left, monitor.rcWork.top - monitor.rcMonitor.top};
                info->ptMaxSize = {monitor.rcWork.right - monitor.rcWork.left, monitor.rcWork.bottom - monitor.rcWork.top};
            }
            return 0;
        }
        case WM_DESTROY: platform::RevokeFileDrop(w.hwnd); break;
        case WM_CONTEXTMENU: {
            if (w.busy) return 0;
            POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const bool fromKeyboard = at.x == -1 && at.y == -1;
            const ui::ExplorerLayout l = Layout(w);
            if (fromKeyboard) { // the menu key: open it beside the row that has the focus
                const ui::ListMetrics m = Metrics(w);
                const std::size_t focus = static_cast<std::size_t>(std::max<long>(0, w.sel.Focus()));
                const float top = l.list.top + ui::CellTop(m, focus, Tab(w).scroll) + m.cellHeight * 0.5f;
                const float left = l.list.left + 6.0f + ui::CellLeft(m, focus) + 48.0f;
                at = {static_cast<LONG>(left * scale), static_cast<LONG>(top * scale)};
                ClientToScreen(w.hwnd, &at);
            } else {
                POINT client = at;
                ScreenToClient(w.hwnd, &client);
                const float cx = static_cast<float>(client.x) / scale, cy = static_cast<float>(client.y) / scale;
                if (l.sidebarShown && Inside(l.sidebar, cx, cy)) {
                    ShowSidebarMenu(w, at);
                    return 0;
                }
                if (!Inside(l.list, cx, cy)) break;
            }
            ShowContextMenu(w, at, fromKeyboard);
            return 0;
        }
        case kWmDrop: {
            std::unique_ptr<DropJob> job(reinterpret_cast<DropJob*>(lParam));
            if (w.busy) Note(w, Tr(L"Busy: the drop was not done"));
            else Transfer(w, job->paths, job->cut, job->folder, false);
            return 0;
        }
        case WM_CLOSE:
            if (w.busy || w.dragging) return 0; // an operation or a drag is still running
            if (w.choose) { // the title bar's close button, Alt+F4: a cancel like the others
                CloseChooser(w);
                return 0;
            }
            break;
        case WM_NCCALCSIZE:
            if (wParam) {
                return 0; // the client is the whole window (there is no system title bar), maximised or not
            }
            break;
        case WM_NCHITTEST: {
            POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            RECT outer{};
            GetWindowRect(w.hwnd, &outer);
            if (!IsZoomed(w.hwnd)) {
                const UINT dpi = GetDpiForWindow(w.hwnd);
                const int edge = GetSystemMetricsForDpi(SM_CXFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi) - 2;
                const bool left = p.x < outer.left + edge, right = p.x >= outer.right - edge;
                const bool top = p.y < outer.top + edge, bottom = p.y >= outer.bottom - edge;
                if (top && left) return HTTOPLEFT;
                if (top && right) return HTTOPRIGHT;
                if (bottom && left) return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
                if (top) return HTTOP;
                if (bottom) return HTBOTTOM;
            }
            ScreenToClient(w.hwnd, &p);
            const float x = static_cast<float>(p.x) / scale, y = static_cast<float>(p.y) / scale;
            if (y >= ui::kExplorerCaptionHDip) return HTCLIENT;
            // The top strip drags the window, except where it holds something clickable.
            const ui::ExplorerLayout l = Layout(w);
            for (const D2D1_RECT_F* r : {&l.minimize, &l.maximize, &l.closeBtn}) {
                if (Inside(*r, x, y)) return HTCLIENT;
            }
            for (const Chip& chip : TabChips(w, l)) {
                if (Inside(chip.rect, x, y)) return HTCLIENT;
            }
            if (Inside(PlusButton(w, l), x, y)) return HTCLIENT;
            return HTCAPTION;
        }
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: return OnKeyDown(w, wParam);
        case WM_CHAR: OnChar(w, static_cast<wchar_t>(wParam)); return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            OnMouseDown(w, GET_X_LPARAM(lParam) / scale, GET_Y_LPARAM(lParam) / scale, message == WM_LBUTTONDBLCLK, false);
            return 0;
        case WM_MBUTTONDOWN: OnMouseDown(w, GET_X_LPARAM(lParam) / scale, GET_Y_LPARAM(lParam) / scale, false, true); return 0;
        case WM_XBUTTONDOWN:
            Execute(w, GET_XBUTTON_WPARAM(wParam) == XBUTTON1 ? ExplorerCommand::Back : ExplorerCommand::Forward);
            return TRUE;
        case WM_MOUSEMOVE: {
            if (w.press.active) {
                if (!(wParam & MK_LBUTTON)) {
                    w.press.active = false;
                } else {
                    const float dx = GET_X_LPARAM(lParam) / scale - w.press.x, dy = GET_Y_LPARAM(lParam) / scale - w.press.y;
                    if (std::hypot(dx, dy) * scale > static_cast<float>(GetSystemMetrics(SM_CXDRAG))) {
                        w.press.active = false;
                        StartDrag(w); // modal: returns when the drop ends
                        return 0;
                    }
                }
            }
            if (w.drag != Win::Drag::None) {
                DragTo(w, GET_X_LPARAM(lParam) / scale, GET_Y_LPARAM(lParam) / scale);
                return 0;
            }
            if (!w.tracking) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, w.hwnd, 0};
                TrackMouseEvent(&track);
                w.tracking = true;
            }
            const float mx = GET_X_LPARAM(lParam) / scale, my = GET_Y_LPARAM(lParam) / scale;
            const int row = RowAt(w, mx, my);
            const ui::ExplorerLayout hl = Layout(w);
            const int caption = Inside(hl.minimize, mx, my) ? 1 : Inside(hl.maximize, mx, my) ? 2 : Inside(hl.closeBtn, mx, my) ? 3 : 0;
            if (row != w.hoverRow || caption != w.captionHover) {
                w.hoverRow = row;
                w.captionHover = caption;
                Paint(w);
            }
            const bool onView = Inside(hl.view, mx, my);
            if (onView != w.viewHover) {
                w.viewHover = onView;
                if (onView) SetTimer(w.hwnd, kViewTimer, 350, nullptr); else KillTimer(w.hwnd, kViewTimer);
                Paint(w);
            }
            UpdateTip(w, mx, my);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kOwnerTimer) {
                // The program that asked is gone (closed, killed): nobody is waiting for an answer.
                if (w.choose && !IsWindow(reinterpret_cast<HWND>(static_cast<UINT_PTR>(w.choose->request.owner)))) {
                    DestroyWindow(w.hwnd);
                } else if (w.choose && w.choose->focusTries < 6) { // seen once with a browser: the first request was refused
                    ++w.choose->focusTries;
                    if (GetForegroundWindow() != w.hwnd) platform::BringToFront(w.hwnd);
                }
                return 0;
            }
            if (wParam == kViewTimer) {
                KillTimer(w.hwnd, kViewTimer);
                if (w.viewHover && !w.busy) ShowViewMenu(w);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            if (message == WM_LBUTTONUP && w.press.active) {
                if (w.press.clickOnUp && w.press.row >= 0 && static_cast<std::size_t>(w.press.row) < w.view.size()) {
                    w.sel.Click(static_cast<std::size_t>(w.press.row));
                    Paint(w);
                }
                w.press.active = false;
            }
            if (w.drag != Win::Drag::None) {
                w.drag = Win::Drag::None;
                if (message == WM_LBUTTONUP) ReleaseCapture();
                Paint(w);
            }
            return 0;
        case WM_MOUSELEAVE:
            tip.Hide();
            if (w.viewHover) {
                w.viewHover = false;
                KillTimer(w.hwnd, kViewTimer);
                Paint(w);
            }
            w.tracking = false;
            if (w.hoverRow != -1 || w.captionHover != 0) {
                w.hoverRow = -1;
                w.captionHover = 0;
                Paint(w);
            }
            return 0;
        case WM_MOUSEWHEEL: {
            core::ExplorerTab& tab = Tab(w);
            const float delta = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA;
            if (tab.view == core::ViewMode::Carousel) { // the wheel turns the carousel
                if (delta != 0.0f && !w.view.empty()) w.sel.Move(delta > 0 ? -1 : 1, false);
                Reveal(w);
                Paint(w);
                return 0;
            }
            tab.scroll = ui::ClampScroll(Metrics(w), tab.scroll - delta * 3.0f * Metrics(w).cellHeight);
            Paint(w);
            return 0;
        }
        default: break;
        }
        return DefWindowProcW(w.hwnd, message, wParam, lParam);
    }

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) {
            auto* win = static_cast<Win*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
            win->hwnd = window; // CreateWindowExW has not returned yet
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(win));
        }
        auto* win = reinterpret_cast<Win*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (!win) return DefWindowProcW(window, message, wParam, lParam);
        Impl* self = win->owner;
        if (message == WM_NCDESTROY) {
            const LRESULT result = DefWindowProcW(window, message, wParam, lParam);
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            self->DestroyWin(window);
            return result;
        }
        return self->OnWindow(*win, message, wParam, lParam);
    }
};

Explorer::Explorer() : impl_(std::make_unique<Impl>()) {}

Explorer::~Explorer() { Stop(); }

bool Explorer::Start(HINSTANCE instance) {
    if (impl_->thread.joinable()) return true;
    impl_->instance = instance;
    std::atomic<bool> ready{false};
    impl_->thread = std::thread([this, &ready] { impl_->Run(ready); });
    while (!ready) std::this_thread::yield();
    return impl_->messageWindow != nullptr;
}

void Explorer::SetDefaultView(const std::string& name) {
    gDefaultView = static_cast<int>(name == "icons"      ? core::ViewMode::Grid
                                    : name == "large"    ? core::ViewMode::GridLarge
                                    : name == "xl"       ? core::ViewMode::GridXL
                                    : name == "carousel" ? core::ViewMode::Carousel
                                                         : core::ViewMode::Details);
}

void Explorer::SetStartup(bool restoreSession, bool thisPc) {
    gRestoreSession = restoreSession;
    gStartAtThisPc = thisPc;
}

void Explorer::Stop() {
    if (!impl_->thread.joinable()) return;
    PostThreadMessageW(impl_->threadId, WM_QUIT, 0, 0);
    impl_->thread.join();
}

bool Explorer::Busy() const { return impl_->tasks.load() > 0; }

std::vector<std::wstring> Explorer::Choose(const core::ChooseRequest& request, int* filterIndex) {
    if (!impl_->messageWindow) return {};
    auto promise = std::make_shared<std::promise<std::vector<std::wstring>>>();
    std::future<std::vector<std::wstring>> answer = promise->get_future();
    auto filterOut = std::make_shared<int>(-1);
    auto* job = new Impl::ChooseJob{request, promise, filterOut};
    if (!PostMessageW(impl_->messageWindow, kWmChoose, 0, reinterpret_cast<LPARAM>(job))) {
        delete job;
        return {};
    }
    std::vector<std::wstring> chosen = answer.get();
    if (filterIndex) *filterIndex = *filterOut;
    return chosen;
}

void Explorer::Reveal(const std::wstring& path) {
    if (impl_->messageWindow) PostMessageW(impl_->messageWindow, kWmOpen, 1, reinterpret_cast<LPARAM>(new std::wstring(path)));
}

void Explorer::Open(const std::wstring& path, const std::wstring& select) {
    if (impl_->messageWindow) {
        PostMessageW(impl_->messageWindow, kWmOpen, 0, reinterpret_cast<LPARAM>(new std::wstring(select.empty() ? path : path + L'\n' + select)));
    }
}

} // namespace bruma::shell

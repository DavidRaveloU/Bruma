#include "shell/spotlight.h"

#include <d2d1_3.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <ctime>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include "core/calc.h"
#include "core/i18n.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/spotlight_match.h"
#include "core/spotify.h"
#include "core/usage_log.h"
#include "core/wox_match.h"
#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/app_index.h"
#include "platform/clipboard.h"
#include "platform/focus.h"
#include "platform/update_check.h"
#include "shell/panel_motion.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
using core::i18n::Format;
using core::i18n::Tr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kMessageClass[] = L"BrumaSpotlightMsg";
constexpr wchar_t kWindowClass[] = L"BrumaSpotlight";
constexpr UINT kWmTrigger = WM_APP + 1;
constexpr UINT kWmIndexReady = WM_APP + 2;
constexpr UINT kWmIconsReady = WM_APP + 3;
constexpr UINT_PTR kCaretTimer = 1;
constexpr UINT kCaretMs = 530;
constexpr std::chrono::minutes kIndexMaxAge{5};
// Measures in DIP. The window is the card plus a margin all round that holds its shadow.
constexpr float kWidth = 720.0f;
constexpr float kMargin = 28.0f;
constexpr float kFieldHeight = 56.0f;
constexpr float kHeaderHeight = 30.0f;
constexpr float kRowHeight = 44.0f;
constexpr float kFooterHeight = 44.0f;
constexpr float kListPad = 6.0f;
constexpr float kPad = 8.0f;
constexpr float kRadius = 16.0f;
constexpr float kRowRadius = 10.0f;
constexpr float kIconSize = 28.0f;
constexpr int kShadowSteps = 12;
constexpr int kMaxApps = 7;
constexpr int kMaxSuggestions = 5;
constexpr size_t kMaxQuery = 200;
constexpr UINT_PTR kFocusTimer = 2;
constexpr UINT kFocusPollMs = 120;
constexpr ULONGLONG kFocusGraceMs = 1500;

enum class Kind { Update, App, Calc, Web };

// Bruma's own file explorer is an application too: a row in the list with no installed program behind it.
constexpr wchar_t kFilesId[] = L"bruma:files";

struct Result {
    Kind kind = Kind::App;
    std::wstring title;
    std::wstring subtitle;
    std::wstring id; // parsing name, the calculator's answer, or the URL
    std::wstring description;
    platform::AppEntry app; // for an app: what the icon loader needs
};

long long UnixNow() { return static_cast<long long>(std::time(nullptr)); }

std::wstring UsagePath() {
    return core::Join(core::Join(core::RoamingAppData(), L"Bruma"), L"spotlight-usage.txt");
}

std::wstring ReadUtf8(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    std::wstring out;
    // A usage file is a few tens of kilobytes; anything bigger is not ours.
    if (GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < (1 << 20)) {
        std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
        DWORD read = 0;
        if (ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr)) {
            const int n = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(read), nullptr, 0);
            out.resize(static_cast<size_t>(n));
            MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(read), out.data(), n);
        }
    }
    CloseHandle(file);
    return out;
}

void WriteUtf8(const std::wstring& path, const std::wstring& text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string bytes(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), bytes.data(), n, nullptr, nullptr);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(file);
}

std::string Utf8(const std::wstring& text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring ClipboardText() {
    std::wstring out;
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* text = static_cast<const wchar_t*>(GlobalLock(data))) {
            out = text;
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return out;
}

} // namespace

struct Spotlight::Impl {
    HINSTANCE instance = nullptr;
    std::thread thread;
    platform::UpdateChecker* updates = nullptr;
    std::function<void()> openFiles;
    std::atomic<bool> calculator{true}; // read on the Spotlight thread, set from the UI thread
    std::atomic<bool> web{true};
    std::atomic<DWORD> threadId{0};
    HWND messageWindow = nullptr;

    ComPtr<IDWriteFactory> dwrite;
    // Its own device: the shell's is single-threaded and belongs to the bar's thread. Made on
    // the first opening and kept, so every later opening is as fast as it can be.
    gfx::Device device;
    bool deviceReady = false;
    gfx::Surface surface;
    PanelMotion motion;

    // ---------------------------------------------------------------- app index and usage
    struct IndexedApp {
        platform::AppEntry app;
        std::wstring folded;
        std::wstring foldedDesc;
    };

    static Result AppResult(const platform::AppEntry& app) {
        Result result;
        result.kind = Kind::App;
        result.title = app.name;
        result.subtitle = app.packaged ? Tr(L"Store") : Tr(L"Application");
        result.id = app.parsing;
        result.description = app.description;
        result.app = app;
        return result;
    }
    std::mutex indexLock;
    std::vector<IndexedApp> index;
    std::chrono::steady_clock::time_point indexedAt{};
    std::atomic<bool> indexing{false};
    core::UsageCounts usage;
    std::mutex iconLock;
    std::map<std::wstring, std::shared_ptr<const platform::AppIconPixels>> icons; // cache, may hold nulls
    std::thread iconThread;
    std::atomic<bool> iconBusy{false};

    // ---------------------------------------------------------------- the open window
    struct Session {
        bool open = false;
        HWND window = nullptr;
        float scale = 1.0f;
        std::wstring query;
        size_t caret = 0;
        bool caretOn = true;
        std::vector<Result> results;
        int selected = 0;
        int hover = -1;
        int width = 0; // the window, in pixels
        int height = 0;
        bool sawForeground = false;
        ULONGLONG openedAt = 0;

        ComPtr<IDWriteTextFormat> queryFont;
        ComPtr<IDWriteTextFormat> rowFont;
        ComPtr<IDWriteTextFormat> smallFont;
        ComPtr<IDWriteTextFormat> iconFont;
        ComPtr<IDWriteTextFormat> chipFont;
        std::map<std::wstring, ComPtr<ID2D1Bitmap>> bitmaps;
    } s;

    // ================================================================ thread
    void Run(std::atomic<bool>& ready) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()));

        const auto registerClass = [&](const wchar_t* name, WNDPROC proc) {
            WNDCLASSEXW windowClass{};
            windowClass.cbSize = sizeof(windowClass);
            windowClass.lpfnWndProc = proc;
            windowClass.hInstance = instance;
            windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            windowClass.lpszClassName = name;
            RegisterClassExW(&windowClass);
        };
        registerClass(kMessageClass, MessageProc);
        registerClass(kWindowClass, WindowProc);
        messageWindow = CreateWindowExW(0, kMessageClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);

        usage = core::ParseUsage(ReadUtf8(UsagePath()));
        threadId = GetCurrentThreadId();
        ready = true;
        RefreshIndex();

        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        Close();
        if (iconThread.joinable()) iconThread.join();
        if (messageWindow) DestroyWindow(messageWindow);
        dwrite.Reset();
        if (SUCCEEDED(com)) CoUninitialize();
    }

    static Impl* From(HWND window) { return reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA)); }
    static void Attach(HWND window, LPARAM lParam) {
        auto* self = static_cast<Impl*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    static LRESULT CALLBACK MessageProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) Attach(window, lParam);
        Impl* self = From(window);
        if (self && message == kWmTrigger) {
            self->Toggle();
            return 0;
        }
        if (self && message == kWmIconsReady) {
            if (self->s.open) self->Paint();
            return 0;
        }
        if (self && message == kWmIndexReady) {
            if (self->s.open) {
                self->UpdateResults();
                self->Resize();
                self->Paint();
            }
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    // ================================================================ index
    // The apps are listed on a worker thread (it takes a few hundred milliseconds) and swapped in
    // when done; the list in use stays valid meanwhile.
    void RefreshIndex() {
        if (indexing.exchange(true)) return;
        const HWND notify = messageWindow;
        std::thread([this, notify] {
            std::vector<platform::AppEntry> apps = platform::EnumerateApps();
            std::vector<IndexedApp> fresh;
            fresh.reserve(apps.size());
            for (platform::AppEntry& app : apps) {
                IndexedApp indexed;
                indexed.folded = core::Fold(app.name);
                indexed.foldedDesc = core::Fold(app.description);
                indexed.app = std::move(app);
                fresh.push_back(std::move(indexed));
            }
            {
                std::lock_guard<std::mutex> lock(indexLock);
                index = std::move(fresh);
                indexedAt = std::chrono::steady_clock::now();
            }
            indexing = false;
            core::Log(L"spotlight: indexed apps");
            PostMessageW(notify, kWmIndexReady, 0, 0);
        }).detach();
    }

    // ================================================================ results
    // An available update leads the list when nothing is typed or the query points at it; the
    // same words offer a manual check when none is known.
    void AddUpdateRow(const std::wstring& trimmed) {
        if (!updates) return;
        const platform::UpdateStatus status = updates->Status();
        const std::wstring words = L"update bruma software update actualizar actualizacion upgrade";
        const bool asked = trimmed.size() >= 3 && core::WoxFuzzyMatch(trimmed, words).score > 0;
        if (status.available) {
            if (!trimmed.empty() && !asked) return;
            Result row;
            row.kind = Kind::Update;
            row.title = Format(Tr(L"Update Bruma to {0}"), {Widen(status.release.tag)});
            row.subtitle = Tr(L"Enter to update");
            row.id = L"update";
            s.results.push_back(std::move(row));
        } else if (asked) {
            Result row;
            row.kind = Kind::Update;
            row.title = Tr(L"Check for Updates");
            row.subtitle = status.checked ? Tr(L"Bruma is up to date") : Tr(L"Not checked yet");
            s.results.push_back(std::move(row));
        }
    }

    // The file explorer leads the list when a word of its name or what it is called elsewhere starts the query.
    void AddFilesRow(const std::wstring& trimmed) {
        if (!openFiles || trimmed.empty()) return;
        const std::wstring words = L" files file explorer explorador archivos carpetas folders bruma ";
        if (words.find(L" " + trimmed) == std::wstring::npos) return;
        Result row;
        row.kind = Kind::App;
        row.title = Tr(L"Files");
        row.subtitle = Tr(L"Application");
        row.id = kFilesId;
        row.description = Tr(L"File explorer");
        s.results.push_back(std::move(row));
    }

    static std::wstring Widen(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }

    void UpdateResults() {
        s.results.clear();
        const std::wstring folded = core::Fold(s.query);
        std::wstring trimmed = folded;
        while (!trimmed.empty() && trimmed.back() == L' ') trimmed.pop_back();
        while (!trimmed.empty() && trimmed.front() == L' ') trimmed.erase(trimmed.begin());

        AddUpdateRow(trimmed);
        AddFilesRow(trimmed);

        if (trimmed.empty()) {
            // Nothing typed: what is opened most.
            std::vector<std::pair<int, const IndexedApp*>> favourites;
            std::lock_guard<std::mutex> lock(indexLock);
            const long long now = UnixNow();
            for (const IndexedApp& app : index) {
                const auto it = usage.find(app.app.parsing);
                if (it != usage.end()) favourites.push_back({core::FrecencyScore(it->second, now), &app});
            }
            std::stable_sort(favourites.begin(), favourites.end(),
                             [](const auto& a, const auto& b) { return a.first > b.first; });
            for (size_t i = 0; i < favourites.size() && i < kMaxSuggestions; ++i) {
                s.results.push_back(AppResult(favourites[i].second->app));
            }
            s.selected = 0;
            return;
        }

        double answer = 0.0;
        if (calculator && core::Evaluate(s.query, answer)) {
            const std::wstring text = core::FormatNumber(answer);
            s.results.push_back({Kind::Calc, text, Tr(L"Calculator · Enter to copy"), text});
        }

        std::vector<std::pair<int, const IndexedApp*>> scored;
        {
            std::lock_guard<std::mutex> lock(indexLock);
            const long long now = UnixNow();
            for (const IndexedApp& app : index) {
                // The best of the name and, at half weight, the description: it only finds what the
                // name did not, and never outranks an app whose own name matched.
                int total = core::WoxFuzzyMatch(trimmed, app.folded).score;
                if (!app.foldedDesc.empty()) total = std::max(total, core::WoxFuzzyMatch(trimmed, app.foldedDesc).score / 2);
                if (total <= 0) continue;
                // Wox scores sit around 50-160; times ten, the usage bonus (capped at 99) only
                // reorders apps whose match is already close.
                total *= 10;
                const auto it = usage.find(app.app.parsing);
                if (it != usage.end()) total += std::min(core::FrecencyScore(it->second, now), 99);
                scored.push_back({total, &app});
            }
            std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) {
                return a.first != b.first ? a.first > b.first : a.second->folded < b.second->folded;
            });
            for (size_t i = 0; i < scored.size() && i < static_cast<size_t>(kMaxApps); ++i) {
                s.results.push_back(AppResult(scored[i].second->app));
            }
        }

        // The encoded text is plain ASCII, so widening it byte by byte is exact.
        const std::string encoded = core::UrlEncode(Utf8(s.query));
        if (web) s.results.push_back({Kind::Web, Format(Tr(L"Search the web for “{0}”"), {s.query}), Tr(L"Web"),
                             L"https://www.google.com/search?q=" + std::wstring(encoded.begin(), encoded.end())});
        s.selected = 0;
    }

    // ================================================================ session
    void Toggle() {
        if (s.open) Close();
        else Open();
    }

    // One line of the list: a section header or a result.
    struct Line {
        bool header = false;
        int index = -1;        // into s.results, for a result
        Kind kind = Kind::App; // the section, for a header
        float top = 0.0f;      // DIPs from the top of the list
        float height = 0.0f;
    };

    static const wchar_t* SectionName(Kind kind) {
        switch (kind) {
        case Kind::Update: return Tr(L"Software Update");
        case Kind::App: return Tr(L"Applications");
        case Kind::Calc: return Tr(L"Calculator");
        case Kind::Web: return Tr(L"Web");
        }
        return L"";
    }

    static const wchar_t* ActionName(Kind kind) {
        switch (kind) {
        case Kind::Update: return Tr(L"Update Bruma");
        case Kind::App: return Tr(L"Open Application");
        case Kind::Calc: return Tr(L"Copy Answer");
        case Kind::Web: return Tr(L"Search the Web");
        }
        return L"";
    }

    std::vector<Line> Lines() const {
        std::vector<Line> lines;
        float top = 0.0f;
        bool first = true;
        Kind current = Kind::App;
        for (int i = 0; i < static_cast<int>(s.results.size()); ++i) {
            const Kind kind = s.results[static_cast<size_t>(i)].kind;
            if (first || kind != current) {
                lines.push_back({true, -1, kind, top, kHeaderHeight});
                top += kHeaderHeight;
                current = kind;
                first = false;
            }
            lines.push_back({false, i, kind, top, kRowHeight});
            top += kRowHeight;
        }
        return lines;
    }

    float ListHeight() const {
        const std::vector<Line> lines = Lines();
        return lines.empty() ? 0.0f : lines.back().top + lines.back().height;
    }

    // The card is the field alone until there is something to list.
    float CardHeight() const {
        if (s.results.empty()) return kFieldHeight;
        return kFieldHeight + 1.0f + kListPad + ListHeight() + kListPad + 1.0f + kFooterHeight;
    }

    int WindowHeightPx() const { return static_cast<int>((CardHeight() + 2 * kMargin) * s.scale); }

    void Open() {
        s = Session{};
        if (!deviceReady) deviceReady = device.Create();
        if (!deviceReady) {
            core::Log(L"spotlight: no graphics device");
            return;
        }
        s.scale = static_cast<float>(GetDpiForSystem()) / 96.0f;
        bool stale = false;
        {
            std::lock_guard<std::mutex> lock(indexLock);
            stale = index.empty() || std::chrono::steady_clock::now() - indexedAt > kIndexMaxAge;
        }
        if (stale) RefreshIndex();
        UpdateResults();

        POINT cursor{};
        GetCursorPos(&cursor);
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &info);
        s.width = static_cast<int>((kWidth + 2 * kMargin) * s.scale);
        s.height = WindowHeightPx();
        const int monitorW = info.rcMonitor.right - info.rcMonitor.left;
        const int monitorH = info.rcMonitor.bottom - info.rcMonitor.top;
        const int x = info.rcMonitor.left + (monitorW - s.width) / 2;
        const int y = info.rcMonitor.top + static_cast<int>(monitorH * 0.2f) - static_cast<int>(kMargin * s.scale);

        // No WS_EX_NOACTIVATE: it has to take the foreground to receive typing.
        s.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, kWindowClass,
                                   L"BrumaSpotlight", WS_POPUP, x, y, s.width, s.height, nullptr, nullptr, instance,
                                   this);
        if (!s.window) {
            core::Log(L"spotlight: the window could not be created");
            return;
        }
        s.open = true;
        s.openedAt = GetTickCount64();
        if (!CreateFonts()) {
            Close();
            return;
        }
        Paint();
        if (!surface.Valid()) {
            Close();
            return;
        }
        motion.Cancel(s.window);
        motion.Prepare(device, surface, 0.5f);
        SetWindowPos(s.window, HWND_TOPMOST, x, y, s.width, s.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        platform::BringToFront(s.window);
        SetFocus(s.window);
        motion.Open(s.window, device, surface);
        SetTimer(s.window, kCaretTimer, kCaretMs, nullptr);
        SetTimer(s.window, kFocusTimer, kFocusPollMs, nullptr);
    }

    void Close() {
        HWND window = s.window;
        s.open = false;
        s.window = nullptr;
        if (window) {
            KillTimer(window, kCaretTimer);
            KillTimer(window, kFocusTimer);
            motion.Cancel(window);
        }
        if (deviceReady) surface.Detach(device);
        s.queryFont.Reset();
        s.rowFont.Reset();
        s.smallFont.Reset();
        s.iconFont.Reset();
        s.chipFont.Reset();
        s.bitmaps.clear();
        s.results.clear();
        if (window) DestroyWindow(window);
    }

    // Makes the card taller or shorter for the rows it now has.
    void Resize() {
        if (!s.window) return;
        const int height = WindowHeightPx();
        if (height == s.height) return;
        s.height = height;
        SetWindowPos(s.window, nullptr, 0, 0, s.width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    bool CreateFonts() {
        const auto font = [&](const wchar_t* family, float dip, DWRITE_FONT_WEIGHT weight,
                              ComPtr<IDWriteTextFormat>& out) {
            if (FAILED(dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                DWRITE_FONT_STRETCH_NORMAL, dip, L"en-us", out.GetAddressOf()))) {
                return;
            }
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        };
        font(th::UiFont, 18.0f, DWRITE_FONT_WEIGHT_NORMAL, s.queryFont);
        font(th::UiFont, 14.0f, DWRITE_FONT_WEIGHT_NORMAL, s.rowFont);
        font(th::UiFont, 12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, s.smallFont);
        font(th::IconFont, 18.0f, DWRITE_FONT_WEIGHT_NORMAL, s.iconFont);
        font(th::UiFont, 13.0f, DWRITE_FONT_WEIGHT_NORMAL, s.chipFont);
        return s.queryFont && s.rowFont && s.smallFont && s.iconFont && s.chipFont;
    }

    // ================================================================ geometry (DIPs)
    // Where the list starts, in window DIPs.
    static float ListTop() { return kMargin + kFieldHeight + 1.0f + kListPad; }

    static D2D1_RECT_F LineRect(const Line& line) {
        const float top = ListTop() + line.top;
        return D2D1::RectF(kMargin + kPad, top, kMargin + kWidth - kPad, top + line.height);
    }

    // `x`, `y` in window pixels; the result row there, or -1.
    int RowAt(int x, int y) const {
        const float dx = x / s.scale;
        const float dy = y / s.scale;
        for (const Line& line : Lines()) {
            if (line.header) continue;
            const D2D1_RECT_F r = LineRect(line);
            if (dx >= r.left && dx < r.right && dy >= r.top && dy < r.bottom) return line.index;
        }
        return -1;
    }

    // ================================================================ icons
    // An icon is fetched from the shell on a worker thread (it can take a second the first
    // time): painting only ever looks in the cache, so typing never waits on it.
    int IconRequestPx() const {
        // Twice what is drawn: the card scales it down smoothly, which is what keeps edges clean.
        return std::max(64, static_cast<int>(kIconSize * s.scale + 0.5f) * 2);
    }

    std::shared_ptr<const platform::AppIconPixels> CachedIcon(const std::wstring& parsing, bool& known) {
        std::lock_guard<std::mutex> lock(iconLock);
        const auto it = icons.find(parsing);
        known = it != icons.end();
        return known ? it->second : nullptr;
    }

    // Starts loading what is not cached yet, if no load is running (the next one is picked up
    // when this one reports in).
    void LoadMissingIcons() {
        std::vector<platform::AppEntry> missing;
        for (const Result& result : s.results) {
            if (result.kind != Kind::App) continue;
            bool known = false;
            CachedIcon(result.id, known);
            if (!known) missing.push_back(result.app);
        }
        if (missing.empty() || iconBusy.exchange(true)) return;
        if (iconThread.joinable()) iconThread.join();
        const int px = IconRequestPx();
        const HWND notify = messageWindow;
        iconThread = std::thread([this, missing, px, notify] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            for (const platform::AppEntry& app : missing) {
                auto pixels = platform::LoadAppIcon(app, px);
                std::lock_guard<std::mutex> lock(iconLock);
                icons[app.parsing] = pixels;
            }
            if (SUCCEEDED(com)) CoUninitialize();
            iconBusy = false;
            PostMessageW(notify, kWmIconsReady, 0, 0);
        });
    }

    // ================================================================ painting
    ID2D1Bitmap* IconBitmap(ID2D1DeviceContext* context, const std::wstring& parsing) {
        const auto cached = s.bitmaps.find(parsing);
        if (cached != s.bitmaps.end()) return cached->second.Get();

        bool known = false;
        const auto pixels = CachedIcon(parsing, known);
        if (!known) return nullptr; // still loading: a placeholder is drawn, and it is repainted on arrival
        ComPtr<ID2D1Bitmap> bitmap;
        if (pixels && pixels->size > 0) {
            context->CreateBitmap(D2D1::SizeU(pixels->size, pixels->size), pixels->bgra.data(), pixels->size * 4,
                                  D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                                           D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                  bitmap.GetAddressOf());
        }
        s.bitmaps[parsing] = bitmap;
        return bitmap.Get();
    }

    static D2D1_COLOR_F WithAlpha(D2D1_COLOR_F color, float alpha) {
        color.a = alpha;
        return color;
    }

    static void Text(ID2D1DeviceContext* c, ID2D1SolidColorBrush* brush, const std::wstring& text,
                     IDWriteTextFormat* format, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color,
                     DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        brush->SetColor(color);
        format->SetTextAlignment(align);
        c->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, rect, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // The width of `text` in `format`, in DIPs.
    float TextWidth(const std::wstring& text, IDWriteTextFormat* format) {
        ComPtr<IDWriteTextLayout> layout;
        dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, 4000.0f, 100.0f,
                                 layout.GetAddressOf());
        DWRITE_TEXT_METRICS metrics{};
        if (layout) layout->GetMetrics(&metrics);
        return metrics.widthIncludingTrailingWhitespace;
    }

    void Paint() {
        if (!s.open || !s.window) return;
        RECT client{};
        GetClientRect(s.window, &client);
        if (client.right <= 0 || client.bottom <= 0) return;
        const float dpi = 96.0f * s.scale;
        if (!surface.Valid()) {
            if (!surface.Attach(device, s.window, client.right, client.bottom, dpi)) return;
        } else if (!surface.Resize(device, client.right, client.bottom)) {
            return;
        }
        surface.Draw(device, [&](ID2D1DeviceContext* c, float, float) { Render(c); });
        LoadMissingIcons();
    }

    void Render(ID2D1DeviceContext* c) {
        ComPtr<ID2D1SolidColorBrush> brush;
        c->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), brush.GetAddressOf());
        if (!brush) return;
        ID2D1SolidColorBrush* b = brush.Get();
        const D2D1_RECT_F card = D2D1::RectF(kMargin, kMargin, kMargin + kWidth, kMargin + CardHeight());
        const auto rounded = [](const D2D1_RECT_F& r, float radius) { return D2D1::RoundedRect(r, radius, radius); };
        const D2D1_COLOR_F white = th::Ink;

        // A soft shadow: rounded rects that grow and fade, pushed down a little.
        for (int i = 0; i < kShadowSteps; ++i) {
            const float grow = (kShadowSteps - i) * 1.5f;
            const D2D1_RECT_F r = D2D1::RectF(card.left - grow, card.top - grow + 8.0f, card.right + grow,
                                              card.bottom + grow + 8.0f);
            b->SetColor(D2D1::ColorF(0, 0, 0, 0.03f));
            c->FillRoundedRectangle(rounded(r, kRadius + grow), b);
        }

        // The card, with a faint light edge.
        b->SetColor(th::BarBg);
        c->FillRoundedRectangle(rounded(card, kRadius), b);
        b->SetColor(WithAlpha(white, 0.10f));
        c->DrawRoundedRectangle(rounded(D2D1::RectF(card.left + 0.5f, card.top + 0.5f, card.right - 0.5f, card.bottom - 0.5f),
                                        kRadius - 0.5f),
                                b, 1.0f);

        // The field.
        const float fieldBottom = card.top + kFieldHeight;
        Text(c, b, L"", s.iconFont.Get(), D2D1::RectF(card.left + 14, card.top, card.left + 44, fieldBottom),
             th::TextDim, DWRITE_TEXT_ALIGNMENT_CENTER);
        const float textLeft = card.left + 54;
        const D2D1_RECT_F textRect = D2D1::RectF(textLeft, card.top, card.right - 20, fieldBottom);
        if (s.query.empty()) {
            Text(c, b, Tr(L"Search apps, calculate or search the web"), s.queryFont.Get(), textRect, WithAlpha(th::TextDim, 0.75f));
        } else {
            Text(c, b, s.query, s.queryFont.Get(), textRect, th::Text);
        }
        if (s.caretOn) {
            const float x = textLeft + TextWidth(s.query.substr(0, s.caret), s.queryFont.Get());
            b->SetColor(th::Accent);
            c->FillRoundedRectangle(rounded(D2D1::RectF(x, card.top + 17, x + 1.5f, fieldBottom - 17), 0.75f), b);
        }

        if (s.results.empty()) return;
        b->SetColor(WithAlpha(white, 0.07f));
        c->FillRectangle(D2D1::RectF(card.left, fieldBottom, card.right, fieldBottom + 1.0f), b);

        // The list.
        for (const Line& line : Lines()) {
            const D2D1_RECT_F row = LineRect(line);
            if (line.header) {
                Text(c, b, SectionName(line.kind), s.smallFont.Get(),
                     D2D1::RectF(row.left + 10, row.top + 4, row.right, row.bottom), WithAlpha(th::TextDim, 0.9f));
                continue;
            }
            const Result& result = s.results[static_cast<size_t>(line.index)];
            const bool selected = line.index == s.selected;
            if (selected) {
                b->SetColor(WithAlpha(white, 0.09f));
                c->FillRoundedRectangle(rounded(row, kRowRadius), b);
            }

            // The icon sits on whole pixels so it is never resampled off the grid.
            const float scale = s.scale;
            const float iconLeft = std::round((row.left + 10) * scale) / scale;
            const float iconTop = std::round((row.top + (kRowHeight - kIconSize) * 0.5f) * scale) / scale;
            const D2D1_RECT_F iconRect = D2D1::RectF(iconLeft, iconTop, iconLeft + kIconSize, iconTop + kIconSize);
            if (result.kind == Kind::App && result.id != kFilesId) {
                if (ID2D1Bitmap* bitmap = IconBitmap(c, result.id)) {
                    c->DrawBitmap(bitmap, iconRect, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
                } else {
                    b->SetColor(WithAlpha(white, 0.06f));
                    c->FillRoundedRectangle(rounded(iconRect, 7.0f), b);
                }
            } else {
                b->SetColor(WithAlpha(th::Accent, result.kind == Kind::Web ? 0.20f : 0.32f));
                c->FillRoundedRectangle(rounded(iconRect, 7.0f), b);
                Text(c, b, result.id == kFilesId ? L"\uE8B7" : result.kind == Kind::Calc ? L"" : result.kind == Kind::Update ? L"" : L"", s.iconFont.Get(), iconRect, th::Text,
                     DWRITE_TEXT_ALIGNMENT_CENTER);
            }

            const float titleLeft = iconRect.right + 12;
            Text(c, b, result.title, s.rowFont.Get(), D2D1::RectF(titleLeft, row.top, row.right - 120, row.bottom), th::Text);
            // What the program says it is, beside its name; it is clipped before it reaches the type.
            if (!result.description.empty()) {
                const float descLeft = titleLeft + TextWidth(result.title, s.rowFont.Get()) + 10;
                const float descRight = row.right - 112;
                if (descRight - descLeft > 40) {
                    Text(c, b, result.description, s.chipFont.Get(), D2D1::RectF(descLeft, row.top, descRight, row.bottom),
                         WithAlpha(th::TextDim, 0.9f));
                }
            }
            Text(c, b, result.subtitle, s.rowFont.Get(), D2D1::RectF(row.right - 200, row.top, row.right - 12, row.bottom),
                 WithAlpha(th::TextDim, 0.85f), DWRITE_TEXT_ALIGNMENT_TRAILING);
        }

        // The footer: what Enter does with the selected row.
        const float footerTop = card.bottom - kFooterHeight;
        b->SetColor(WithAlpha(white, 0.07f));
        c->FillRectangle(D2D1::RectF(card.left, footerTop - 1.0f, card.right, footerTop), b);
        Text(c, b, L"Spotlight", s.smallFont.Get(), D2D1::RectF(card.left + 18, footerTop, card.left + 200, card.bottom),
             WithAlpha(th::TextDim, 0.8f));
        if (s.selected >= 0 && s.selected < static_cast<int>(s.results.size())) {
            const std::wstring action = ActionName(s.results[static_cast<size_t>(s.selected)].kind);
            const float chipRight = card.right - 14;
            const D2D1_RECT_F chip = D2D1::RectF(chipRight - 26, footerTop + 11, chipRight, footerTop + 33);
            b->SetColor(WithAlpha(white, 0.12f));
            c->FillRoundedRectangle(rounded(chip, 6.0f), b);
            Text(c, b, L"↵", s.chipFont.Get(), chip, th::Text, DWRITE_TEXT_ALIGNMENT_CENTER);
            Text(c, b, action, s.rowFont.Get(), D2D1::RectF(card.left + 200, footerTop, chip.left - 10, card.bottom), th::Text,
                 DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
    }

    // ================================================================ input
    void TextChanged() {
        if (s.query.size() > kMaxQuery) s.query.resize(kMaxQuery);
        s.caret = std::min(s.caret, s.query.size());
        s.caretOn = true;
        UpdateResults();
        Resize();
        Paint();
    }

    void Insert(const std::wstring& text) {
        std::wstring clean;
        for (const wchar_t c : text) {
            if (c >= 32 && c != 127) clean += c;
        }
        if (clean.empty() || s.query.size() + clean.size() > kMaxQuery) return;
        s.query.insert(s.caret, clean);
        s.caret += clean.size();
        TextChanged();
    }

    void Activate(int which) {
        if (which < 0 || which >= static_cast<int>(s.results.size())) return;
        const Result result = s.results[static_cast<size_t>(which)];
        Close();
        switch (result.kind) {
        case Kind::Update:
            if (!updates) break;
            if (result.id.empty()) {
                updates->CheckNow();
            } else if (!platform::LaunchUpdater()) {
                // A build tree or a portable copy has no installer beside it: the release page does.
                ShellExecuteW(nullptr, L"open", L"https://github.com/DavidRaveloU/Bruma/releases/latest", nullptr, nullptr,
                              SW_SHOWNORMAL);
            }
            break;
        case Kind::App:
            if (result.id == kFilesId) {
                if (openFiles) openFiles();
                break;
            }
            core::CountUse(usage, result.id, UnixNow());
            WriteUtf8(UsagePath(), core::FormatUsage(usage));
            std::thread([id = result.id] { platform::LaunchApp(id); }).detach();
            break;
        case Kind::Calc:
            platform::ClipboardWatcher::SetText(result.id);
            break;
        case Kind::Web:
            std::thread([url = result.id] {
                ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }).detach();
            break;
        }
    }

    void Move(int delta) {
        const int count = static_cast<int>(s.results.size());
        if (count == 0) return;
        s.selected = (s.selected + delta + count) % count;
        s.caretOn = true;
        Paint();
    }

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) Attach(window, lParam);
        Impl* self = From(window);
        if (!self || window != self->s.window) return DefWindowProcW(window, message, wParam, lParam);
        return self->OnWindow(window, message, wParam, lParam);
    }

    LRESULT OnWindow(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint;
            BeginPaint(window, &paint);
            EndPaint(window, &paint);
            Paint();
            return 0;
        }
        case WM_TIMER:
            if (motion.OnTimer(window, wParam)) return 0;
            if (wParam == kCaretTimer) {
                s.caretOn = !s.caretOn;
                Paint();
            } else if (wParam == kFocusTimer) {
                // Belt and braces: it also closes when the foreground moves without a WM_ACTIVATE.
                const bool front = GetForegroundWindow() == window;
                if (front) s.sawForeground = true;
                else if (s.sawForeground || GetTickCount64() - s.openedAt > kFocusGraceMs) Close();
            }
            return 0;
        case WM_CHAR:
            if (wParam >= 32 && wParam != 127) {
                const wchar_t c = static_cast<wchar_t>(wParam);
                Insert(std::wstring(1, c));
            }
            return 0;
        case WM_KEYDOWN: {
            const bool ctrl = GetKeyState(VK_CONTROL) < 0;
            switch (wParam) {
            case VK_ESCAPE:
                if (s.query.empty()) Close();
                else {
                    s.query.clear();
                    s.caret = 0;
                    TextChanged();
                }
                return 0;
            case VK_RETURN: Activate(s.selected); return 0;
            case VK_DOWN: Move(1); return 0;
            case VK_UP: Move(-1); return 0;
            case VK_TAB: Move(GetKeyState(VK_SHIFT) < 0 ? -1 : 1); return 0;
            case VK_LEFT:
                if (s.caret > 0) --s.caret;
                s.caretOn = true;
                Paint();
                return 0;
            case VK_RIGHT:
                if (s.caret < s.query.size()) ++s.caret;
                s.caretOn = true;
                Paint();
                return 0;
            case VK_HOME: s.caret = 0; Paint(); return 0;
            case VK_END: s.caret = s.query.size(); Paint(); return 0;
            case VK_BACK:
                if (s.caret > 0) {
                    size_t from = s.caret - 1;
                    if (ctrl) {
                        while (from > 0 && s.query[from] == L' ') --from;
                        while (from > 0 && s.query[from - 1] != L' ') --from;
                    }
                    s.query.erase(from, s.caret - from);
                    s.caret = from;
                    TextChanged();
                }
                return 0;
            case VK_DELETE:
                if (s.caret < s.query.size()) {
                    s.query.erase(s.caret, 1);
                    TextChanged();
                }
                return 0;
            case 'V':
                if (ctrl) {
                    Insert(ClipboardText());
                    return 0;
                }
                break;
            default: break;
            }
            break;
        }
        case WM_MOUSEMOVE: {
            const int row = RowAt(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (row != s.hover) {
                s.hover = row;
                if (row >= 0) s.selected = row;
                Paint();
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            const int row = RowAt(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (row >= 0) Activate(row);
            return 0;
        }
        case WM_ACTIVATE:
            // Clicking away closes it, as in macOS.
            if (LOWORD(wParam) == WA_INACTIVE && s.open) Close();
            return 0;
        case WM_KILLFOCUS:
            if (s.open) Close();
            return 0;
        default:
            break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

Spotlight::Spotlight() : impl_(std::make_unique<Impl>()) {}

Spotlight::~Spotlight() { Stop(); }

bool Spotlight::Start(HINSTANCE instance) {
    if (impl_->thread.joinable()) return true;
    impl_->instance = instance;
    std::atomic<bool> ready{false};
    impl_->thread = std::thread([this, &ready] { impl_->Run(ready); });
    while (!ready) std::this_thread::yield();
    return impl_->messageWindow != nullptr;
}

void Spotlight::Stop() {
    if (!impl_->thread.joinable()) return;
    PostThreadMessageW(impl_->threadId, WM_QUIT, 0, 0);
    impl_->thread.join();
}

void Spotlight::SetUpdates(platform::UpdateChecker* updates) { impl_->updates = updates; }

void Spotlight::SetSources(bool calculator, bool web) {
    impl_->calculator = calculator;
    impl_->web = web;
}

void Spotlight::SetOpenFiles(std::function<void()> openFiles) { impl_->openFiles = std::move(openFiles); }

void Spotlight::Trigger() {
    if (impl_->messageWindow) PostMessageW(impl_->messageWindow, kWmTrigger, 0, 0);
}

} // namespace bruma::shell

#include "shell/spotlight.h"

#include <d2d1.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include "core/calc.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/spotlight_match.h"
#include "core/spotify.h"
#include "core/usage_log.h"
#include "platform/app_index.h"
#include "platform/clipboard.h"
#include "platform/focus.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kMessageClass[] = L"BrumaSpotlightMsg";
constexpr wchar_t kWindowClass[] = L"BrumaSpotlight";
constexpr UINT kWmTrigger = WM_APP + 1;
constexpr UINT kWmIndexReady = WM_APP + 2;
constexpr UINT_PTR kCaretTimer = 1;
constexpr UINT kCaretMs = 530;
constexpr std::chrono::minutes kIndexMaxAge{5};

// Measures in DIP.
constexpr float kWidth = 640.0f;
constexpr float kFieldHeight = 60.0f;
constexpr float kRowHeight = 46.0f;
constexpr float kPad = 10.0f;
constexpr float kRadius = 16.0f;
constexpr float kIconSize = 28.0f;
constexpr int kMaxApps = 7;
constexpr int kMaxSuggestions = 5;
constexpr size_t kMaxQuery = 200;

enum class Kind { App, Calc, Web };

struct Result {
    Kind kind = Kind::App;
    std::wstring title;
    std::wstring subtitle;
    std::wstring id; // parsing name, the calculator's answer, or the URL
};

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
    std::atomic<DWORD> threadId{0};
    HWND messageWindow = nullptr;

    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;

    // ---------------------------------------------------------------- app index and usage
    struct IndexedApp {
        platform::AppEntry app;
        std::wstring folded;
    };
    std::mutex indexLock;
    std::vector<IndexedApp> index;
    std::chrono::steady_clock::time_point indexedAt{};
    std::atomic<bool> indexing{false};
    core::UsageCounts usage;
    std::map<std::wstring, std::shared_ptr<const platform::AppIconPixels>> icons; // cache, may hold nulls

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
        int width = 0;
        int height = 0;

        ComPtr<ID2D1HwndRenderTarget> target;
        ComPtr<ID2D1SolidColorBrush> brush;
        ComPtr<IDWriteTextFormat> queryFont;
        ComPtr<IDWriteTextFormat> rowFont;
        ComPtr<IDWriteTextFormat> smallFont;
        ComPtr<IDWriteTextFormat> iconFont;
        std::map<std::wstring, ComPtr<ID2D1Bitmap>> bitmaps; // per render target
    } s;

    // ================================================================ thread
    void Run(std::atomic<bool>& ready) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf());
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
        if (messageWindow) DestroyWindow(messageWindow);
        d2d.Reset();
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
    void UpdateResults() {
        s.results.clear();
        const std::wstring folded = core::Fold(s.query);
        std::wstring trimmed = folded;
        while (!trimmed.empty() && trimmed.back() == L' ') trimmed.pop_back();
        while (!trimmed.empty() && trimmed.front() == L' ') trimmed.erase(trimmed.begin());

        if (trimmed.empty()) {
            // Nothing typed: what is opened most.
            std::vector<std::pair<int, const IndexedApp*>> favourites;
            std::lock_guard<std::mutex> lock(indexLock);
            for (const IndexedApp& app : index) {
                const auto it = usage.find(app.app.parsing);
                if (it != usage.end()) favourites.push_back({it->second, &app});
            }
            std::stable_sort(favourites.begin(), favourites.end(),
                             [](const auto& a, const auto& b) { return a.first > b.first; });
            for (size_t i = 0; i < favourites.size() && i < kMaxSuggestions; ++i) {
                s.results.push_back({Kind::App, favourites[i].second->app.name, L"Application",
                                     favourites[i].second->app.parsing});
            }
            s.selected = 0;
            return;
        }

        double answer = 0.0;
        if (core::Evaluate(s.query, answer)) {
            const std::wstring text = core::FormatNumber(answer);
            s.results.push_back({Kind::Calc, text, L"Calculator · Enter to copy", text});
        }

        std::vector<std::pair<int, const IndexedApp*>> scored;
        {
            std::lock_guard<std::mutex> lock(indexLock);
            for (const IndexedApp& app : index) {
                const int match = core::MatchScore(app.folded, trimmed);
                if (match == 0) continue;
                const auto it = usage.find(app.app.parsing);
                scored.push_back({core::RankScore(match, it == usage.end() ? 0 : it->second), &app});
            }
            std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            for (size_t i = 0; i < scored.size() && i < static_cast<size_t>(kMaxApps); ++i) {
                s.results.push_back({Kind::App, scored[i].second->app.name, L"Application", scored[i].second->app.parsing});
            }
        }

        // The encoded text is plain ASCII, so widening it byte by byte is exact.
        const std::string encoded = core::UrlEncode(Utf8(s.query));
        s.results.push_back({Kind::Web, L"Search the web for “" + s.query + L"”", L"Web",
                             L"https://www.google.com/search?q=" + std::wstring(encoded.begin(), encoded.end())});
        s.selected = 0;
    }

    // ================================================================ session
    void Toggle() {
        if (s.open) Close();
        else Open();
    }

    void Open() {
        s = Session{};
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
        s.width = static_cast<int>(kWidth * s.scale);
        s.height = HeightFor(static_cast<int>(s.results.size()));
        const int monitorW = info.rcMonitor.right - info.rcMonitor.left;
        const int monitorH = info.rcMonitor.bottom - info.rcMonitor.top;
        const int x = info.rcMonitor.left + (monitorW - s.width) / 2;
        const int y = info.rcMonitor.top + static_cast<int>(monitorH * 0.2f);

        s.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kWindowClass, L"BrumaSpotlight", WS_POPUP, x, y,
                                   s.width, s.height, nullptr, nullptr, instance, this);
        if (!s.window || !CreateTarget()) {
            core::Log(L"spotlight: the window could not be created");
            Close();
            return;
        }
        const DWORD round = 2; // DWMWCP_ROUND
        DwmSetWindowAttribute(s.window, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
        s.open = true;
        ShowWindow(s.window, SW_SHOW);
        platform::BringToFront(s.window);
        SetFocus(s.window);
        SetTimer(s.window, kCaretTimer, kCaretMs, nullptr);
        Paint();
    }

    void Close() {
        HWND window = s.window;
        if (window) KillTimer(window, kCaretTimer);
        s.target.Reset();
        s.brush.Reset();
        s.queryFont.Reset();
        s.rowFont.Reset();
        s.smallFont.Reset();
        s.iconFont.Reset();
        s.bitmaps.clear();
        s.window = nullptr;
        s.open = false;
        s.results.clear();
        if (window) DestroyWindow(window);
    }

    int HeightFor(int rows) const {
        float height = kPad + kFieldHeight + kPad;
        if (rows > 0) height += 1.0f + kPad * 0.5f + rows * kRowHeight + kPad * 0.5f;
        return static_cast<int>(height * s.scale);
    }

    void Resize() {
        if (!s.window || !s.target) return;
        const int height = HeightFor(static_cast<int>(s.results.size()));
        if (height == s.height) return;
        s.height = height;
        SetWindowPos(s.window, nullptr, 0, 0, s.width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        s.target->Resize(D2D1::SizeU(static_cast<UINT>(s.width), static_cast<UINT>(height)));
    }

    bool CreateTarget() {
        const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT>(s.width), static_cast<UINT>(s.height));
        if (FAILED(d2d->CreateHwndRenderTarget(
                D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
                                             96.0f, 96.0f),
                D2D1::HwndRenderTargetProperties(s.window, size, D2D1_PRESENT_OPTIONS_IMMEDIATELY),
                s.target.GetAddressOf()))) {
            return false;
        }
        s.target->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), s.brush.GetAddressOf());
        const auto font = [&](const wchar_t* family, float dip, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& out) {
            if (FAILED(dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                dip * s.scale, L"en-us", out.GetAddressOf()))) {
                return;
            }
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        };
        font(th::UiFont, 22.0f, DWRITE_FONT_WEIGHT_NORMAL, s.queryFont);
        font(th::UiFont, 15.0f, DWRITE_FONT_WEIGHT_NORMAL, s.rowFont);
        font(th::UiFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL, s.smallFont);
        font(th::IconFont, 18.0f, DWRITE_FONT_WEIGHT_NORMAL, s.iconFont);
        if (s.smallFont) s.smallFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (s.iconFont) s.iconFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        return s.brush && s.queryFont && s.rowFont && s.smallFont && s.iconFont;
    }

    // ================================================================ geometry
    float Px(float dip) const { return dip * s.scale; }

    D2D1_RECT_F RowRect(int row) const {
        const float top = Px(kPad + kFieldHeight + kPad * 0.5f + 1.0f + kPad * 0.5f) + row * Px(kRowHeight);
        return D2D1::RectF(Px(kPad), top, static_cast<float>(s.width) - Px(kPad), top + Px(kRowHeight));
    }

    int RowAt(int x, int y) const {
        for (int i = 0; i < static_cast<int>(s.results.size()); ++i) {
            const D2D1_RECT_F r = RowRect(i);
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return i;
        }
        return -1;
    }

    // ================================================================ painting
    ID2D1Bitmap* IconBitmap(const std::wstring& parsing) {
        const auto cached = s.bitmaps.find(parsing);
        if (cached != s.bitmaps.end()) return cached->second.Get();

        auto pixels = icons.find(parsing) != icons.end() ? icons[parsing] : nullptr;
        if (icons.find(parsing) == icons.end()) {
            pixels = platform::LoadAppIcon(parsing);
            icons[parsing] = pixels;
        }
        ComPtr<ID2D1Bitmap> bitmap;
        if (pixels && pixels->size > 0) {
            s.target->CreateBitmap(D2D1::SizeU(pixels->size, pixels->size), pixels->bgra.data(), pixels->size * 4,
                                   D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                                            D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                   bitmap.GetAddressOf());
        }
        s.bitmaps[parsing] = bitmap;
        return bitmap.Get();
    }

    void Text(const std::wstring& text, IDWriteTextFormat* format, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color) {
        s.brush->SetColor(color);
        s.target->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, rect, s.brush.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // Where the caret is, in pixels from the start of the query text.
    float CaretX() {
        ComPtr<IDWriteTextLayout> layout;
        const std::wstring head = s.query.substr(0, s.caret);
        dwrite->CreateTextLayout(head.c_str(), static_cast<UINT32>(head.size()), s.queryFont.Get(), 4000.0f, 100.0f,
                                 layout.GetAddressOf());
        DWRITE_TEXT_METRICS metrics{};
        if (layout) layout->GetMetrics(&metrics);
        return metrics.widthIncludingTrailingWhitespace;
    }

    void Paint() {
        if (!s.target || !s.open) return;
        ID2D1HwndRenderTarget* rt = s.target.Get();
        rt->BeginDraw();
        const float w = static_cast<float>(s.width);
        const float h = static_cast<float>(s.height);
        rt->Clear(th::BarBg);
        s.brush->SetColor(th::BarBorder);
        rt->DrawRectangle(D2D1::RectF(0.5f, 0.5f, w - 0.5f, h - 0.5f), s.brush.Get(), 1.0f);

        // The field: a magnifier, then the text or the placeholder.
        const float fieldTop = Px(kPad);
        const float fieldBottom = fieldTop + Px(kFieldHeight);
        Text(L"", s.iconFont.Get(), D2D1::RectF(Px(kPad + 6), fieldTop, Px(kPad + 38), fieldBottom), th::TextDim);
        const float textLeft = Px(kPad + 48);
        const D2D1_RECT_F textRect = D2D1::RectF(textLeft, fieldTop, w - Px(kPad + 12), fieldBottom);
        s.queryFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        if (s.query.empty()) Text(L"Spotlight Search", s.queryFont.Get(), textRect, th::TextDim);
        else Text(s.query, s.queryFont.Get(), textRect, th::Text);
        if (s.caretOn) {
            const float x = textLeft + CaretX();
            const float pad = Px(15);
            s.brush->SetColor(th::Accent);
            rt->FillRectangle(D2D1::RectF(x, fieldTop + pad, x + std::max(1.5f, Px(1.5f)), fieldBottom - pad), s.brush.Get());
        }

        if (!s.results.empty()) {
            const float lineY = Px(kPad + kFieldHeight + kPad * 0.5f);
            s.brush->SetColor(th::BarBorder);
            rt->FillRectangle(D2D1::RectF(Px(kPad), lineY, w - Px(kPad), lineY + 1.0f), s.brush.Get());
        }

        for (int i = 0; i < static_cast<int>(s.results.size()); ++i) {
            const Result& result = s.results[static_cast<size_t>(i)];
            const D2D1_RECT_F row = RowRect(i);
            if (i == s.selected) {
                s.brush->SetColor(th::AccentSoft);
                rt->FillRoundedRectangle(D2D1::RoundedRect(row, Px(10), Px(10)), s.brush.Get());
            } else if (i == s.hover) {
                s.brush->SetColor(th::HoverBg);
                rt->FillRoundedRectangle(D2D1::RoundedRect(row, Px(10), Px(10)), s.brush.Get());
            }

            const float iconLeft = row.left + Px(12);
            const float iconTop = row.top + (Px(kRowHeight) - Px(kIconSize)) * 0.5f;
            const D2D1_RECT_F iconRect = D2D1::RectF(iconLeft, iconTop, iconLeft + Px(kIconSize), iconTop + Px(kIconSize));
            if (result.kind == Kind::App) {
                if (ID2D1Bitmap* bitmap = IconBitmap(result.id)) rt->DrawBitmap(bitmap, iconRect);
            } else {
                s.brush->SetColor(th::HoverBg);
                rt->FillRoundedRectangle(D2D1::RoundedRect(iconRect, Px(8), Px(8)), s.brush.Get());
                Text(result.kind == Kind::Calc ? L"" : L"", s.iconFont.Get(), iconRect, th::Text);
            }

            const D2D1_RECT_F titleRect = D2D1::RectF(iconRect.right + Px(14), row.top, row.right - Px(120), row.bottom);
            s.rowFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            Text(result.title, s.rowFont.Get(), titleRect, th::Text);
            Text(result.subtitle, s.smallFont.Get(), D2D1::RectF(row.right - Px(240), row.top, row.right - Px(14), row.bottom),
                 th::TextDim);
        }
        if (rt->EndDraw() == D2DERR_RECREATE_TARGET) Close();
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
        case Kind::App:
            core::CountUse(usage, result.id);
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
            if (wParam == kCaretTimer) {
                s.caretOn = !s.caretOn;
                Paint();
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

void Spotlight::Trigger() {
    if (impl_->messageWindow) PostMessageW(impl_->messageWindow, kWmTrigger, 0, 0);
}

} // namespace bruma::shell

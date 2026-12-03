#include "ui/primitives.h"
#include "shell/snip_tool.h"

#include <d2d1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <thread>

#include "core/i18n.h"
#include "core/log.h"
#include "core/snip_geometry.h"
#include "platform/focus.h"
#include "platform/image_output.h"
#include "platform/screen_capture.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
using core::SnipMode;
using core::SnipPoint;
using core::SnipRect;
namespace th = ui::theme;

using core::i18n::Tr;
using core::i18n::TrMark;

namespace {

constexpr wchar_t kMessageClass[] = L"BrumaSnipMsg";
constexpr wchar_t kOverlayClass[] = L"BrumaSnip";
constexpr wchar_t kThumbClass[] = L"BrumaSnipThumb";
constexpr UINT kWmTrigger = WM_APP + 1;

constexpr UINT_PTR kFadeTimer = 1;
constexpr UINT kFadeMs = 16;
constexpr double kFadeInMs = 160.0;
constexpr double kHoldMs = 6000.0;
constexpr double kFadeOutMs = 220.0;
constexpr int kThumbMaxW = 300;
constexpr int kThumbMaxH = 190;
constexpr int kThumbMargin = 24;
constexpr int kThumbRadius = 14;

SnipRect ToSnip(const RECT& r) { return {r.left, r.top, r.right, r.bottom}; }
RECT ToRect(const SnipRect& r) { return {r.left, r.top, r.right, r.bottom}; }
D2D1_RECT_F ToF(const SnipRect& r, int originX, int originY) {
    return D2D1::RectF(static_cast<float>(r.left - originX), static_cast<float>(r.top - originY),
                       static_cast<float>(r.right - originX), static_cast<float>(r.bottom - originY));
}

double NowMs() {
    static LARGE_INTEGER frequency{};
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
}

} // namespace

struct SnipTool::Impl {
    HINSTANCE instance = nullptr;
    std::thread thread;
    std::atomic<DWORD> threadId{0};
    HWND messageWindow = nullptr;
    std::atomic<bool> save{true};
    std::atomic<bool> thumbnail{true};
    std::atomic<bool> clipboard{true};

    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;

    // ------------------------------------------------------------ the overlay session
    struct Session {
        bool active = false;
        HWND window = nullptr;
        platform::Frame frame; // the frozen screen; freed when the session ends
        std::vector<SnipRect> monitors;
        std::vector<SnipRect> windows; // front to back
        SnipMode mode = SnipMode::Region;
        core::SnipBarLayout bar;
        float scale = 1.0f;

        ComPtr<ID2D1HwndRenderTarget> target;
        ComPtr<ID2D1Bitmap> picture;
        ComPtr<ID2D1SolidColorBrush> brush;
        ComPtr<IDWriteTextFormat> label;
        ComPtr<IDWriteTextFormat> icons;

        SnipPoint cursor;   // screen coordinates
        bool dragging = false;
        SnipPoint dragFrom;
        SnipRect selection; // while dragging
        int pressedButton = -1;
        int hoverButton = -1;
        SnipRect hoverRect; // the window or screen under the cursor in those modes
    } s;

    // ------------------------------------------------------------ the corner thumbnail
    struct Thumb {
        HWND window = nullptr;
        HBITMAP image = nullptr;
        int width = 0;
        int height = 0;
        std::wstring path;
        double born = 0.0;
        double deadline = 0.0;
        double leaving = 0.0; // when the fade out started, 0 while it is not
        bool hover = false;
        bool tracking = false;
    } thumb;

    // ============================================================ thread
    void Run(std::atomic<bool>& ready) {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.GetAddressOf());
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                            reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()));

        const auto registerClass = [&](const wchar_t* name, WNDPROC proc, HCURSOR cursor) {
            WNDCLASSEXW windowClass{};
            windowClass.cbSize = sizeof(windowClass);
            windowClass.lpfnWndProc = proc;
            windowClass.hInstance = instance;
            windowClass.hCursor = cursor;
            windowClass.lpszClassName = name;
            RegisterClassExW(&windowClass);
        };
        registerClass(kMessageClass, MessageProc, nullptr);
        registerClass(kOverlayClass, OverlayProc, nullptr);
        registerClass(kThumbClass, ThumbProc, LoadCursorW(nullptr, IDC_HAND));
        messageWindow = CreateWindowExW(0, kMessageClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);
        threadId = GetCurrentThreadId();
        ready = true;

        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        EndSession();
        DestroyThumb();
        if (messageWindow) DestroyWindow(messageWindow);
        d2d.Reset();
        dwrite.Reset();
        if (SUCCEEDED(com)) CoUninitialize();
    }

    static Impl* From(HWND window) {
        return reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    }
    static Impl* Attach(HWND window, LPARAM lParam) {
        auto* self = static_cast<Impl*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return self;
    }

    static LRESULT CALLBACK MessageProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) Attach(window, lParam);
        if (message == kWmTrigger) {
            if (Impl* self = From(window)) self->OnTrigger();
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    // ============================================================ session
    void OnTrigger() {
        if (s.active) {
            EndSession(); // the shortcut again closes it
            return;
        }
        DestroyThumb(); // it must not end up in the picture
        // The picture first, before anything of ours is on screen.
        platform::Frame frame = platform::CaptureVirtualDesktop();
        if (!frame.Valid()) {
            core::Log(L"snip: the screen could not be read");
            return;
        }
        s = Session{};
        s.frame = std::move(frame);
        for (const RECT& r : platform::MonitorRects()) s.monitors.push_back(ToSnip(r));
        for (const RECT& r : platform::VisibleWindowRects()) s.windows.push_back(ToSnip(r));
        POINT cursor{};
        GetCursorPos(&cursor);
        s.cursor = {cursor.x, cursor.y};
        s.scale = static_cast<float>(GetDpiForSystem()) / 96.0f;
        const int monitor = core::MonitorAt(s.monitors, s.cursor);
        if (monitor >= 0) s.bar = core::ComputeSnipBar(s.monitors[static_cast<size_t>(monitor)], s.scale);

        s.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kOverlayClass, L"BrumaSnip", WS_POPUP,
                                   s.frame.x, s.frame.y, s.frame.width, s.frame.height, nullptr, nullptr,
                                   instance, this);
        if (!s.window || !CreateTarget()) {
            core::Log(L"snip: the overlay could not be created");
            EndSession();
            return;
        }
        s.active = true;
        ShowWindow(s.window, SW_SHOW);
        platform::BringToFront(s.window);
        SetFocus(s.window);
        UpdateHover();
        Paint();
    }

    bool CreateTarget() {
        const D2D1_SIZE_U size = D2D1::SizeU(static_cast<UINT>(s.frame.width), static_cast<UINT>(s.frame.height));
        if (FAILED(d2d->CreateHwndRenderTarget(
                D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                             D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
                                             96.0f, 96.0f),
                D2D1::HwndRenderTargetProperties(s.window, size, D2D1_PRESENT_OPTIONS_IMMEDIATELY),
                s.target.GetAddressOf()))) {
            return false;
        }
        if (FAILED(s.target->CreateBitmap(
                size, s.frame.bgra.data(), static_cast<UINT32>(s.frame.width) * 4,
                D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE)),
                s.picture.GetAddressOf()))) {
            return false; // wider than the GPU's texture limit
        }
        s.target->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), s.brush.GetAddressOf());
        const auto format = [&](const wchar_t* font, float size, ComPtr<IDWriteTextFormat>& out) {
            if (FAILED(dwrite->CreateTextFormat(font, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                                DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", out.GetAddressOf()))) {
                return;
            }
            out->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        };
        format(th::UiFont, 13.0f * s.scale, s.label);
        format(th::IconFont, 14.0f * s.scale, s.icons);
        return s.brush && s.label && s.icons;
    }

    void EndSession() {
        s.target.Reset();
        s.picture.Reset();
        s.brush.Reset();
        if (s.dragging) ReleaseCapture();
        HWND window = s.window;
        s.window = nullptr;
        s.active = false;
        s.dragging = false;
        s.frame = platform::Frame{}; // the frozen screen goes back to the system
        s.monitors.clear();
        s.windows.clear();
        if (window) DestroyWindow(window);
    }

    // What the next click would capture in the window and screen modes.
    void UpdateHover() {
        s.hoverRect = {};
        s.hoverButton = s.bar.ButtonAt(s.cursor);
        if (s.hoverButton >= 0 || s.bar.bar.Contains(s.cursor)) return;
        if (s.mode == SnipMode::Window) {
            const int hit = core::RectAt(s.windows, s.cursor);
            if (hit >= 0) s.hoverRect = s.windows[static_cast<size_t>(hit)];
        } else if (s.mode == SnipMode::Screen) {
            const int hit = core::MonitorAt(s.monitors, s.cursor);
            if (hit >= 0) s.hoverRect = s.monitors[static_cast<size_t>(hit)];
        }
    }

    void SetMode(SnipMode mode) {
        s.mode = mode;
        s.dragging = false;
        UpdateHover();
        Paint();
    }

    void Finish(SnipRect area) {
        const SnipRect whole{s.frame.x, s.frame.y, s.frame.x + s.frame.width, s.frame.y + s.frame.height};
        area = core::ClampRect(area, whole);
        if (!core::UsableSelection(area)) return;
        const bool clipboardOnly = GetKeyState(VK_CONTROL) < 0;
        platform::Frame picture = platform::CropFrame(s.frame, ToRect(area));
        EndSession();
        if (!picture.Valid()) return;

        if ((clipboard.load() || clipboardOnly) && !platform::CopyFrameToClipboard(picture)) core::Log(L"snip: the clipboard was busy");
        std::wstring path;
        if (save.load() && !clipboardOnly) {
            path = platform::NewScreenshotPath();
            if (path.empty() || !platform::SaveFrameAsPng(picture, path)) {
                core::Log(L"snip: the PNG could not be saved");
                path.clear();
            }
        }
        core::Log(L"snip: captured %dx%d%ls", picture.width, picture.height,
                  path.empty() ? L" (clipboard only)" : L" (saved)");
        if (thumbnail.load()) ShowThumb(picture, path);
    }

    // ============================================================ painting
    void Paint() {
        if (!s.target || !s.active) return;
        const int ox = s.frame.x;
        const int oy = s.frame.y;
        ID2D1HwndRenderTarget* rt = s.target.Get();
        rt->BeginDraw();
        const D2D1_RECT_F all = D2D1::RectF(0, 0, static_cast<float>(s.frame.width), static_cast<float>(s.frame.height));
        rt->DrawBitmap(s.picture.Get(), all);
        s.brush->SetColor(D2D1::ColorF(0, 0, 0, 0.45f));
        rt->FillRectangle(all, s.brush.Get());

        // The part that will be captured is lifted out of the dim.
        SnipRect lit{};
        if (s.mode == SnipMode::Region) {
            if (s.dragging) lit = s.selection;
        } else {
            lit = s.hoverRect;
        }
        if (lit.Width() > 0 && lit.Height() > 0) {
            const D2D1_RECT_F r = ToF(lit, ox, oy);
            rt->DrawBitmap(s.picture.Get(), r, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, r);
            s.brush->SetColor(s.mode == SnipMode::Region ? D2D1::ColorF(1, 1, 1, 0.95f) : th::Accent);
            const float width = s.mode == SnipMode::Region ? 1.0f : 2.0f * s.scale;
            rt->DrawRectangle(r, s.brush.Get(), width);
            if (s.mode == SnipMode::Region) DrawSizeLabel(lit);
        }
        DrawBar();
        if (rt->EndDraw() == D2DERR_RECREATE_TARGET) EndSession();
    }

    void DrawRounded(const SnipRect& rect, float radius, const D2D1_COLOR_F& color, bool outline = false) {
        const D2D1_ROUNDED_RECT shape = ui::RoundedRect(ToF(rect, s.frame.x, s.frame.y), radius);
        s.brush->SetColor(color);
        if (outline) s.target->DrawRoundedRectangle(shape, s.brush.Get(), 1.0f);
        else s.target->FillRoundedRectangle(shape, s.brush.Get());
    }

    void DrawText(const std::wstring& text, IDWriteTextFormat* format, const SnipRect& rect, const D2D1_COLOR_F& color) {
        s.brush->SetColor(color);
        s.target->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, ToF(rect, s.frame.x, s.frame.y),
                           s.brush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void DrawSizeLabel(const SnipRect& selection) {
        const int w = static_cast<int>(96 * s.scale);
        const int h = static_cast<int>(24 * s.scale);
        const int gap = static_cast<int>(8 * s.scale);
        // Above the selection, or inside its top edge when there is no room up there.
        int top = selection.top - h - gap;
        if (top < s.frame.y) top = selection.top + gap;
        SnipRect box{selection.left, top, selection.left + w, top + h};
        DrawRounded(box, h * 0.5f, D2D1::ColorF(th::BarBg.r, th::BarBg.g, th::BarBg.b, 0.92f));
        DrawText(core::SizeLabel(selection), s.label.Get(), box, th::Text);
    }

    void DrawBar() {
        DrawRounded(s.bar.bar, 14.0f * s.scale, D2D1::ColorF(th::BarBg.r, th::BarBg.g, th::BarBg.b, 0.94f));
        DrawRounded(s.bar.bar, 14.0f * s.scale, th::BarBorder, true);
        static const wchar_t* const kLabels[3] = {TrMark(L"Region"), TrMark(L"Window"), TrMark(L"Screen")};
        const SnipMode modes[3] = {SnipMode::Region, SnipMode::Window, SnipMode::Screen};
        for (int i = 0; i < core::kSnipButtonCount; ++i) {
            const SnipRect& rect = s.bar.button[i];
            const bool active = i < 3 && s.mode == modes[i];
            const bool hover = s.hoverButton == i;
            if (active) DrawRounded(rect, 9.0f * s.scale, th::AccentSoft);
            else if (hover) DrawRounded(rect, 9.0f * s.scale, th::HoverBg);
            if (i < 3) DrawText(Tr(kLabels[i]), s.label.Get(), rect, active || hover ? th::Text : th::TextDim);
            else DrawText(L"", s.icons.Get(), rect, hover ? th::Danger : th::TextDim);
        }
    }

    // ============================================================ overlay window
    static LRESULT CALLBACK OverlayProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) Attach(window, lParam);
        Impl* self = From(window);
        if (!self || window != self->s.window) return DefWindowProcW(window, message, wParam, lParam);
        return self->OnOverlay(window, message, wParam, lParam);
    }

    SnipPoint ScreenPoint(LPARAM lParam) const {
        return {GET_X_LPARAM(lParam) + s.frame.x, GET_Y_LPARAM(lParam) + s.frame.y};
    }

    LRESULT OnOverlay(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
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
        case WM_SETCURSOR: {
            const bool overBar = s.bar.bar.Contains(s.cursor);
            SetCursor(LoadCursorW(nullptr, (s.mode == SnipMode::Region && !overBar) ? IDC_CROSS : IDC_ARROW));
            return TRUE;
        }
        case WM_MOUSEMOVE: {
            s.cursor = ScreenPoint(lParam);
            if (s.dragging) {
                const SnipPoint a = (GetKeyState(VK_MENU) < 0)
                                        ? SnipPoint{2 * s.dragFrom.x - s.cursor.x, 2 * s.dragFrom.y - s.cursor.y}
                                        : s.dragFrom;
                s.selection = core::NormalizeRect(a, s.cursor);
            }
            UpdateHover();
            Paint();
            return 0;
        }
        case WM_LBUTTONDOWN: {
            s.cursor = ScreenPoint(lParam);
            s.pressedButton = s.bar.ButtonAt(s.cursor);
            if (s.pressedButton < 0 && s.mode == SnipMode::Region && !s.bar.bar.Contains(s.cursor)) {
                s.dragging = true;
                s.dragFrom = s.cursor;
                s.selection = {};
                SetCapture(window);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            s.cursor = ScreenPoint(lParam);
            if (s.pressedButton >= 0) {
                const int pressed = s.pressedButton;
                s.pressedButton = -1;
                if (s.bar.ButtonAt(s.cursor) == pressed) OnButton(pressed);
                return 0;
            }
            if (s.dragging) {
                s.dragging = false;
                ReleaseCapture();
                Finish(s.selection);
                if (s.active) Paint(); // too small: still choosing
                return 0;
            }
            if (s.mode != SnipMode::Region && s.hoverRect.Width() > 0) Finish(s.hoverRect);
            return 0;
        }
        case WM_RBUTTONDOWN:
            EndSession();
            return 0;
        case WM_KEYDOWN:
            switch (wParam) {
            case VK_ESCAPE: EndSession(); return 0;
            case 'R': SetMode(SnipMode::Region); return 0;
            case 'W': SetMode(SnipMode::Window); return 0;
            case 'F': SetMode(SnipMode::Screen); return 0;
            case VK_SPACE: SetMode(s.mode == SnipMode::Window ? SnipMode::Region : SnipMode::Window); return 0;
            default: break;
            }
            break;
        case WM_ACTIVATE:
            // Losing the foreground is the click-away.
            if (LOWORD(wParam) == WA_INACTIVE && s.active) EndSession();
            return 0;
        default:
            break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    void OnButton(int index) {
        switch (static_cast<core::SnipButton>(index)) {
        case core::SnipButton::Region: SetMode(SnipMode::Region); break;
        case core::SnipButton::Window: SetMode(SnipMode::Window); break;
        case core::SnipButton::Screen: SetMode(SnipMode::Screen); break;
        case core::SnipButton::Close: EndSession(); break;
        }
    }

    // ============================================================ thumbnail
    void DestroyThumb() {
        if (thumb.window) {
            HWND window = thumb.window;
            thumb.window = nullptr;
            KillTimer(window, kFadeTimer);
            DestroyWindow(window);
        }
        if (thumb.image) DeleteObject(thumb.image);
        thumb = Thumb{};
    }

    void ShowThumb(const platform::Frame& picture, const std::wstring& path) {
        DestroyThumb();
        const float scale = static_cast<float>(GetDpiForSystem()) / 96.0f;
        const float fit = std::min({static_cast<float>(kThumbMaxW) * scale / picture.width,
                                    static_cast<float>(kThumbMaxH) * scale / picture.height, 1.0f});
        const int w = std::max(16, static_cast<int>(picture.width * fit));
        const int h = std::max(16, static_cast<int>(picture.height * fit));

        // The picture scaled down once, so repainting is a plain blit and the full-size copy can go.
        HDC screen = GetDC(nullptr);
        HDC memory = CreateCompatibleDC(screen);
        BITMAPINFO target{};
        target.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        void* bits = nullptr;
        HBITMAP image = CreateDIBSection(screen, &target, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (image) {
            const HGDIOBJ previous = SelectObject(memory, image);
            SetStretchBltMode(memory, HALFTONE);
            SetBrushOrgEx(memory, 0, 0, nullptr);
            BITMAPINFO source{};
            source.bmiHeader = {sizeof(BITMAPINFOHEADER), picture.width, -picture.height, 1, 32, BI_RGB};
            StretchDIBits(memory, 0, 0, w, h, 0, 0, picture.width, picture.height, picture.bgra.data(), &source,
                          DIB_RGB_COLORS, SRCCOPY);
            SelectObject(memory, previous);
        }
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        if (!image) return;

        POINT cursor{};
        GetCursorPos(&cursor);
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY), &info);
        const int margin = static_cast<int>(kThumbMargin * scale);
        const int x = info.rcWork.right - margin - w;
        const int y = info.rcWork.bottom - margin - h;

        thumb.image = image;
        thumb.width = w;
        thumb.height = h;
        thumb.path = path;
        thumb.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
                                       kThumbClass, L"", WS_POPUP, x, y, w, h, nullptr, nullptr, instance, this);
        if (!thumb.window) {
            DeleteObject(image);
            thumb = Thumb{};
            return;
        }
        const int radius = static_cast<int>(kThumbRadius * scale);
        SetWindowRgn(thumb.window, CreateRoundRectRgn(0, 0, w + 1, h + 1, radius, radius), TRUE);
        SetLayeredWindowAttributes(thumb.window, 0, 0, LWA_ALPHA);
        thumb.born = NowMs();
        thumb.deadline = thumb.born + kHoldMs;
        ShowWindow(thumb.window, SW_SHOWNOACTIVATE);
        SetTimer(thumb.window, kFadeTimer, kFadeMs, nullptr);
    }

    static LRESULT CALLBACK ThumbProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) Attach(window, lParam);
        Impl* self = From(window);
        if (!self || window != self->thumb.window) return DefWindowProcW(window, message, wParam, lParam);
        return self->OnThumb(window, message, wParam, lParam);
    }

    LRESULT OnThumb(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint;
            HDC dc = BeginPaint(window, &paint);
            HDC memory = CreateCompatibleDC(dc);
            const HGDIOBJ previous = SelectObject(memory, thumb.image);
            BitBlt(dc, 0, 0, thumb.width, thumb.height, memory, 0, 0, SRCCOPY);
            SelectObject(memory, previous);
            DeleteDC(memory);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_TIMER: {
            const double now = NowMs();
            BYTE alpha = 255;
            if (thumb.leaving > 0.0) {
                const double t = (now - thumb.leaving) / kFadeOutMs;
                if (t >= 1.0) {
                    DestroyThumb();
                    return 0;
                }
                alpha = static_cast<BYTE>(255.0 * (1.0 - t));
            } else if (now - thumb.born < kFadeInMs) {
                alpha = static_cast<BYTE>(255.0 * (now - thumb.born) / kFadeInMs);
            } else if (thumb.hover) {
                thumb.deadline = now + kHoldMs; // looked at: it stays
            } else if (now >= thumb.deadline) {
                thumb.leaving = now;
            }
            SetLayeredWindowAttributes(window, 0, alpha, LWA_ALPHA);
            return 0;
        }
        case WM_MOUSEMOVE:
            if (!thumb.tracking) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
                thumb.tracking = TrackMouseEvent(&track) != FALSE;
            }
            thumb.hover = true;
            return 0;
        case WM_MOUSELEAVE:
            thumb.hover = false;
            thumb.tracking = false;
            return 0;
        case WM_LBUTTONUP:
            // Opens the saved picture; with nothing on disk it is just dismissed.
            if (!thumb.path.empty()) ShellExecuteW(nullptr, L"open", thumb.path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            thumb.leaving = NowMs();
            return 0;
        case WM_RBUTTONUP:
            thumb.leaving = NowMs();
            return 0;
        default:
            break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

SnipTool::SnipTool() : impl_(std::make_unique<Impl>()) {}

SnipTool::~SnipTool() { Stop(); }

bool SnipTool::Start(HINSTANCE instance) {
    if (impl_->thread.joinable()) return true;
    impl_->instance = instance;
    std::atomic<bool> ready{false};
    impl_->thread = std::thread([this, &ready] { impl_->Run(ready); });
    while (!ready) std::this_thread::yield();
    return impl_->messageWindow != nullptr;
}

void SnipTool::Stop() {
    if (!impl_->thread.joinable()) return;
    PostThreadMessageW(impl_->threadId, WM_QUIT, 0, 0);
    impl_->thread.join();
}

void SnipTool::Trigger() {
    if (impl_->messageWindow) PostMessageW(impl_->messageWindow, kWmTrigger, 0, 0);
}

void SnipTool::SetOptions(bool save, bool thumbnail, bool clipboard) {
    impl_->save = save;
    impl_->clipboard = clipboard;
    impl_->thumbnail = thumbnail;
}

} // namespace bruma::shell

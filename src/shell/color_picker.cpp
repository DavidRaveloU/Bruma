#include "shell/color_picker.h"

#include <d2d1.h>
#include <dwrite.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <thread>

#include "core/color_pick.h"
#include "core/log.h"
#include "platform/clipboard.h"
#include "platform/focus.h"
#include "platform/screen_capture.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
using core::Rgb;
using core::SnipPoint;
using core::SnipRect;
namespace th = ui::theme;

namespace {

constexpr wchar_t kMessageClass[] = L"BrumaPickMsg";
constexpr wchar_t kOverlayClass[] = L"BrumaPick";
constexpr UINT kWmTrigger = WM_APP + 1;
constexpr UINT_PTR kCloseTimer = 1;
constexpr UINT kCopiedMs = 650; // how long "Copied" stays before the picker closes

constexpr int kCellDip = 13;     // one screen pixel in the magnifier
constexpr int kLabelDip = 34;    // the colour value under the magnifier
constexpr int kGapDip = 22;      // pointer to magnifier

D2D1_COLOR_F ToColor(Rgb c) { return D2D1::ColorF(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f); }

} // namespace

struct ColorPicker::Impl {
    HINSTANCE instance = nullptr;
    std::thread thread;
    std::atomic<DWORD> threadId{0};
    HWND messageWindow = nullptr;

    ComPtr<ID2D1Factory> d2d;
    ComPtr<IDWriteFactory> dwrite;

    struct Session {
        bool active = false;
        HWND window = nullptr;
        platform::Frame frame;
        std::vector<SnipRect> monitors;
        float scale = 1.0f;
        SnipPoint cursor;
        bool copied = false;
        std::wstring copiedText;

        ComPtr<ID2D1HwndRenderTarget> target;
        ComPtr<ID2D1Bitmap> picture; // the frozen screen, uploaded once
        ComPtr<ID2D1SolidColorBrush> brush;
        ComPtr<IDWriteTextFormat> label;
        ComPtr<IDWriteTextFormat> hint;
    } s;

    // ============================================================ thread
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
            windowClass.lpszClassName = name;
            RegisterClassExW(&windowClass);
        };
        registerClass(kMessageClass, MessageProc);
        registerClass(kOverlayClass, OverlayProc);
        messageWindow = CreateWindowExW(0, kMessageClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);
        threadId = GetCurrentThreadId();
        ready = true;

        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        EndSession();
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
        if (message == kWmTrigger) {
            if (Impl* self = From(window)) self->OnTrigger();
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    // ============================================================ session
    void OnTrigger() {
        if (s.active) {
            EndSession();
            return;
        }
        platform::Frame frame = platform::CaptureVirtualDesktop();
        if (!frame.Valid()) {
            core::Log(L"picker: the screen could not be read");
            return;
        }
        s = Session{};
        s.frame = std::move(frame);
        for (const RECT& r : platform::MonitorRects()) s.monitors.push_back({r.left, r.top, r.right, r.bottom});
        POINT cursor{};
        GetCursorPos(&cursor);
        s.cursor = {cursor.x, cursor.y};
        s.scale = static_cast<float>(GetDpiForSystem()) / 96.0f;

        s.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kOverlayClass, L"BrumaPick", WS_POPUP, s.frame.x,
                                   s.frame.y, s.frame.width, s.frame.height, nullptr, nullptr, instance, this);
        if (!s.window || !CreateTarget()) {
            core::Log(L"picker: the overlay could not be created");
            EndSession();
            return;
        }
        s.active = true;
        core::Log(L"picker: opened");
        ShowWindow(s.window, SW_SHOW);
        platform::BringToFront(s.window);
        SetFocus(s.window);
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
            return false;
        }
        s.target->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 1), s.brush.GetAddressOf());
        const auto format = [&](float size, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& out) {
            if (FAILED(dwrite->CreateTextFormat(th::UiFont, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", out.GetAddressOf()))) {
                return;
            }
            out->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        };
        format(14.0f * s.scale, DWRITE_FONT_WEIGHT_SEMI_BOLD, s.label);
        format(11.0f * s.scale, DWRITE_FONT_WEIGHT_NORMAL, s.hint);
        return s.brush && s.label && s.hint;
    }

    void EndSession() {
        if (s.window) KillTimer(s.window, kCloseTimer);
        s.target.Reset();
        s.picture.Reset();
        s.brush.Reset();
        HWND window = s.window;
        s.window = nullptr;
        s.active = false;
        s.frame = platform::Frame{};
        s.monitors.clear();
        if (window) DestroyWindow(window);
    }

    // The colour of the screen pixel at `p`; black outside the picture.
    Rgb PixelAt(SnipPoint p) const {
        const int x = p.x - s.frame.x;
        const int y = p.y - s.frame.y;
        if (x < 0 || y < 0 || x >= s.frame.width || y >= s.frame.height) return {};
        const std::uint8_t* px = s.frame.bgra.data() + (static_cast<size_t>(y) * s.frame.width + x) * 4;
        return {px[2], px[1], px[0]};
    }

    bool InPicture(SnipPoint p) const {
        return p.x >= s.frame.x && p.y >= s.frame.y && p.x < s.frame.x + s.frame.width &&
               p.y < s.frame.y + s.frame.height;
    }

    void Pick(bool shift, bool ctrl) {
        const Rgb colour = PixelAt(s.cursor);
        const std::wstring text = shift ? core::FormatRgb(colour) : ctrl ? core::FormatHsl(colour) : core::FormatHex(colour);
        if (!platform::ClipboardWatcher::SetText(text)) core::Log(L"picker: the clipboard was busy");
        core::Log(L"picker: picked %ls", core::FormatHex(colour).c_str());
        s.copied = true;
        s.copiedText = text;
        SetTimer(s.window, kCloseTimer, kCopiedMs, nullptr);
        Paint();
    }

    // ============================================================ painting
    D2D1_RECT_F ToF(const SnipRect& r) const {
        return D2D1::RectF(static_cast<float>(r.left - s.frame.x), static_cast<float>(r.top - s.frame.y),
                           static_cast<float>(r.right - s.frame.x), static_cast<float>(r.bottom - s.frame.y));
    }

    void Fill(const SnipRect& rect, const D2D1_COLOR_F& color) {
        s.brush->SetColor(color);
        s.target->FillRectangle(ToF(rect), s.brush.Get());
    }

    void Paint() {
        if (!s.target || !s.active) return;
        ID2D1HwndRenderTarget* rt = s.target.Get();
        rt->BeginDraw();
        // The frozen screen is the background, untouched: a picker must not tint what it samples.
        rt->DrawBitmap(s.picture.Get(), D2D1::RectF(0, 0, static_cast<float>(s.frame.width),
                                                     static_cast<float>(s.frame.height)));
        DrawLoupe();
        if (rt->EndDraw() == D2DERR_RECREATE_TARGET) EndSession();
    }

    void DrawText(const std::wstring& text, IDWriteTextFormat* format, const SnipRect& rect, const D2D1_COLOR_F& color) {
        s.brush->SetColor(color);
        s.target->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, ToF(rect), s.brush.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    void DrawLoupe() {
        const int cell = std::max(2, static_cast<int>(kCellDip * s.scale));
        const int grid = cell * core::kLoupeCells;
        const int labelH = static_cast<int>(kLabelDip * s.scale);
        const int gap = static_cast<int>(kGapDip * s.scale);
        const int monitor = core::MonitorAt(s.monitors, s.cursor);
        const SnipRect bounds = monitor >= 0 ? s.monitors[static_cast<size_t>(monitor)] : SnipRect{};
        // The whole card (grid and label) is placed as one box.
        const SnipRect card = core::LoupePlacement(s.cursor, grid, gap, {bounds.left, bounds.top, bounds.right,
                                                                         bounds.bottom - labelH - 6 - static_cast<int>(HintHeight()) - 4});
        const SnipRect gridRect = card;
        const SnipRect labelRect{card.left, card.bottom + 6, card.right, card.bottom + 6 + labelH};
        const float radius = 10.0f * s.scale;

        // Shadow and frame.
        s.brush->SetColor(D2D1::ColorF(0, 0, 0, 0.35f));
        s.target->FillRoundedRectangle(
            D2D1::RoundedRect(ToF({gridRect.left - 2, gridRect.top + 2, gridRect.right + 2, labelRect.bottom + 4}),
                              radius + 2, radius + 2),
            s.brush.Get());

        // The magnified pixels, clipped to the rounded box.
        ComPtr<ID2D1RoundedRectangleGeometry> clip;
        d2d->CreateRoundedRectangleGeometry(D2D1::RoundedRect(ToF(gridRect), radius, radius), clip.GetAddressOf());
        ID2D1Layer* layer = nullptr;
        ComPtr<ID2D1Layer> layerHolder;
        s.target->CreateLayer(nullptr, layerHolder.GetAddressOf());
        layer = layerHolder.Get();
        s.target->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), clip.Get()), layer);
        const SnipRect source = core::LoupeSource(s.cursor);
        for (int row = 0; row < core::kLoupeCells; ++row) {
            for (int col = 0; col < core::kLoupeCells; ++col) {
                const SnipPoint at{source.left + col, source.top + row};
                const SnipRect box{gridRect.left + col * cell, gridRect.top + row * cell, gridRect.left + (col + 1) * cell,
                                   gridRect.top + (row + 1) * cell};
                if (InPicture(at)) Fill(box, ToColor(PixelAt(at)));
                else Fill(box, D2D1::ColorF(0.08f, 0.1f, 0.12f, 1.0f));
            }
        }
        s.target->PopLayer();

        // The pixel under the pointer: a white square with a dark one inside, readable on any colour.
        const int mid = core::kLoupeCells / 2;
        const SnipRect centre{gridRect.left + mid * cell, gridRect.top + mid * cell, gridRect.left + (mid + 1) * cell,
                              gridRect.top + (mid + 1) * cell};
        s.brush->SetColor(D2D1::ColorF(0, 0, 0, 0.9f));
        s.target->DrawRectangle(ToF({centre.left - 1, centre.top - 1, centre.right + 1, centre.bottom + 1}), s.brush.Get(),
                                1.5f * s.scale);
        s.brush->SetColor(D2D1::ColorF(1, 1, 1, 1));
        s.target->DrawRectangle(ToF(centre), s.brush.Get(), 1.5f * s.scale);
        s.brush->SetColor(D2D1::ColorF(1, 1, 1, 0.35f));
        s.target->DrawRoundedRectangle(D2D1::RoundedRect(ToF(gridRect), radius, radius), s.brush.Get(), 1.0f);

        // The value, on the colour itself so it reads as the swatch.
        const Rgb colour = PixelAt(s.cursor);
        s.brush->SetColor(ToColor(colour));
        s.target->FillRoundedRectangle(D2D1::RoundedRect(ToF(labelRect), radius, radius), s.brush.Get());
        s.brush->SetColor(D2D1::ColorF(1, 1, 1, 0.35f));
        s.target->DrawRoundedRectangle(D2D1::RoundedRect(ToF(labelRect), radius, radius), s.brush.Get(), 1.0f);
        const D2D1_COLOR_F ink = core::PrefersDarkText(colour) ? D2D1::ColorF(0.07f, 0.09f, 0.1f, 1.0f)
                                                               : D2D1::ColorF(1, 1, 1, 1);
        DrawText(s.copied ? L"Copied  " + s.copiedText : core::FormatHex(colour), s.label.Get(), labelRect, ink);

        if (!s.copied) DrawHint(card, bounds, labelRect.bottom + 4);
    }

    // The key hints under the card. The pill is as wide as its text needs (plus padding) and
    // centred on the card, kept inside the monitor, so a long hint is never clipped.
    void DrawHint(const SnipRect& card, const SnipRect& bounds, int top) {
        static const wchar_t kHint[] = L"Shift  RGB   ·   Ctrl  HSL   ·   Esc";
        ComPtr<IDWriteTextLayout> layout;
        dwrite->CreateTextLayout(kHint, static_cast<UINT32>(wcslen(kHint)), s.hint.Get(), 1000.0f, 100.0f,
                                 layout.GetAddressOf());
        DWRITE_TEXT_METRICS metrics{};
        if (layout) layout->GetMetrics(&metrics);
        const int width = static_cast<int>(metrics.widthIncludingTrailingWhitespace + 24.0f * s.scale);
        const int height = static_cast<int>(HintHeight());
        int left = (card.left + card.right - width) / 2;
        left = std::clamp(left, bounds.left, std::max(bounds.left, bounds.right - width));
        const SnipRect pill{left, top, left + width, top + height};
        s.brush->SetColor(D2D1::ColorF(th::BarBg.r, th::BarBg.g, th::BarBg.b, 0.92f));
        s.target->FillRoundedRectangle(D2D1::RoundedRect(ToF(pill), height * 0.5f, height * 0.5f), s.brush.Get());
        DrawText(kHint, s.hint.Get(), pill, th::TextDim);
    }

    float HintHeight() const { return 24.0f * s.scale; }

    // ============================================================ window
    static LRESULT CALLBACK OverlayProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) Attach(window, lParam);
        Impl* self = From(window);
        if (!self || window != self->s.window) return DefWindowProcW(window, message, wParam, lParam);
        return self->OnOverlay(window, message, wParam, lParam);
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
        case WM_SETCURSOR:
            SetCursor(s.copied ? LoadCursorW(nullptr, IDC_ARROW) : nullptr); // the magnifier is the pointer
            return TRUE;
        case WM_MOUSEMOVE:
            if (s.copied) return 0;
            s.cursor = {GET_X_LPARAM(lParam) + s.frame.x, GET_Y_LPARAM(lParam) + s.frame.y};
            Paint();
            return 0;
        case WM_LBUTTONUP:
            if (!s.copied) Pick(GetKeyState(VK_SHIFT) < 0, GetKeyState(VK_CONTROL) < 0);
            return 0;
        case WM_RBUTTONDOWN:
            EndSession();
            return 0;
        case WM_TIMER:
            if (wParam == kCloseTimer) EndSession();
            return 0;
        case WM_KEYDOWN: {
            int dx = 0;
            int dy = 0;
            switch (wParam) {
            case VK_ESCAPE: EndSession(); return 0;
            case VK_LEFT: dx = -1; break;
            case VK_RIGHT: dx = 1; break;
            case VK_UP: dy = -1; break;
            case VK_DOWN: dy = 1; break;
            case VK_RETURN:
                if (!s.copied) Pick(GetKeyState(VK_SHIFT) < 0, GetKeyState(VK_CONTROL) < 0);
                return 0;
            default: break;
            }
            if ((dx || dy) && !s.copied) {
                const SnipPoint next{s.cursor.x + dx, s.cursor.y + dy};
                if (InPicture(next)) {
                    s.cursor = next;
                    SetCursorPos(next.x, next.y); // the real pointer follows, so a click lands where the loupe says
                    Paint();
                }
                return 0;
            }
            break;
        }
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE && s.active) {
                core::Log(L"picker: lost activation");
                EndSession();
            }
            return 0;
        default:
            break;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

ColorPicker::ColorPicker() : impl_(std::make_unique<Impl>()) {}

ColorPicker::~ColorPicker() { Stop(); }

bool ColorPicker::Start(HINSTANCE instance) {
    if (impl_->thread.joinable()) return true;
    impl_->instance = instance;
    std::atomic<bool> ready{false};
    impl_->thread = std::thread([this, &ready] { impl_->Run(ready); });
    while (!ready) std::this_thread::yield();
    return impl_->messageWindow != nullptr;
}

void ColorPicker::Stop() {
    if (!impl_->thread.joinable()) return;
    PostThreadMessageW(impl_->threadId, WM_QUIT, 0, 0);
    impl_->thread.join();
}

void ColorPicker::Trigger() {
    if (impl_->messageWindow) PostMessageW(impl_->messageWindow, kWmTrigger, 0, 0);
}

} // namespace bruma::shell

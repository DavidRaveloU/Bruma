#include "shell/toast_banner.h"

#include <algorithm>
#include <cwchar>

#include "core/log.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kClassName[] = L"BrumaToast";
constexpr UINT_PTR kMotionTimer = 1;
constexpr UINT kMotionSlackMs = 20;

constexpr float kWidthDip = 340.0f;
constexpr float kHeightDip = 76.0f;
constexpr float kRadius = 16.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kInsetDip = 16.0f;
constexpr ULONGLONG kLingerMs = 5000;

// Honours Windows' "Animation effects" switch, so reduced motion is respected.
bool AnimationsEnabled() {
    BOOL enabled = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    return enabled != FALSE;
}

bool MakeFormat(IDWriteFactory* factory, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& out) {
    if (FAILED(factory->CreateTextFormat(th::UiFont, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                         DWRITE_FONT_STRETCH_NORMAL, th::TextSize, L"en-us",
                                         out.GetAddressOf()))) {
        return false;
    }
    out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return SUCCEEDED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR));
}

} // namespace

bool ToastBanner::Create(gfx::Device& device, HINSTANCE instance) {
    device_ = &device;

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    if (!MakeFormat(dwrite_.Get(), DWRITE_FONT_WEIGHT_NORMAL, app_) ||
        !MakeFormat(dwrite_.Get(), DWRITE_FONT_WEIGHT_SEMI_BOLD, title_) ||
        !MakeFormat(dwrite_.Get(), DWRITE_FONT_WEIGHT_NORMAL, body_)) {
        return false;
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // Unlike the bar's panels it must not activate: it appears on its own, over
    // whatever the user is working in.
    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP, kClassName,
        L"BrumaToast", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd_ != nullptr;
}

float ToastBanner::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

void ToastBanner::Tick(platform::Notifications& notifications, float dpi, const RECT& barPx,
                       bool allowShow) {
    if (!hwnd_) return;
    allowShow = allowShow && !quiet_;

    if (hasPending_ && allowShow) {
        hasPending_ = false;
        Present(pending_, dpi, barPx);
        ownClick_ = std::move(pendingClick_);
    }

    const unsigned revision = notifications.Revision();
    if (revision != revision_) {
        revision_ = revision;
        const std::vector<core::NotificationEntry> arrived = arrivals_.Observe(
            notifications.Items(), notifications.Access() == platform::NotificationAccess::Allowed);
        if (!arrived.empty() && allowShow) Present(arrived.front(), dpi, barPx);
    }

    if (!visible_) return;
    // Pointer over the banner holds it open, so a long message can be read.
    POINT cursor{};
    RECT rect{};
    if (GetCursorPos(&cursor) && GetWindowRect(hwnd_, &rect) && PtInRect(&rect, cursor)) {
        deadline_ = GetTickCount64() + kLingerMs;
    } else if (GetTickCount64() >= deadline_ || !allowShow) {
        Dismiss();
    }
}

void ToastBanner::Present(const core::NotificationEntry& entry, float dpi, const RECT& barPx) {
    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };

    core::Log(L"toast: id %u from %ls", entry.id, entry.aumid.c_str());
    entry_ = entry;
    ownClick_ = nullptr;
    deadline_ = GetTickCount64() + kLingerMs;

    const int widthPx = px(kWidthDip);
    const int heightPx = px(kHeightDip);
    int left = barPx.right - px(th::BarMarginX) - widthPx;
    int top = barPx.bottom + px(th::BarMarginY);

    const HMONITOR monitor = MonitorFromRect(&barPx, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info)) {
        const int margin = px(th::BarMarginX);
        left = std::clamp(left, static_cast<int>(info.rcMonitor.left) + margin,
                          static_cast<int>(info.rcMonitor.right) - margin - widthPx);
        top = std::clamp(top, static_cast<int>(info.rcMonitor.top) + margin,
                         static_cast<int>(info.rcMonitor.bottom) - margin - heightPx);
    }

    // Already on screen: swap the text in place, no second entrance.
    if (visible_ && phase_ != Phase::Closing) {
        Paint();
        return;
    }

    KillTimer(hwnd_, kMotionTimer);
    phase_ = Phase::Idle;
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx, SWP_NOACTIVATE);
    Paint();
    const bool animate = AnimationsEnabled();
    // Starts invisible; the slide itself carries the position.
    if (surface_.Valid()) surface_.SetMotion(*device_, animate ? 0.0f : 1.0f, 1.0f);
    // No BringToFront: showing without activating is the point.
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);

    visible_ = surface_.Valid();
    if (visible_ && animate) BeginMotion(Phase::Opening);
}

void ToastBanner::Dismiss() {
    if (!visible_) return;
    visible_ = false;
    if (AnimationsEnabled() && IsWindowVisible(hwnd_)) {
        BeginMotion(Phase::Closing);
        return;
    }
    KillTimer(hwnd_, kMotionTimer);
    phase_ = Phase::Idle;
    ShowWindow(hwnd_, SW_HIDE);
}

void ToastBanner::BeginMotion(Phase phase) {
    const bool opening = phase == Phase::Opening;
    const int durationMs = opening ? th::motion::ToastOpenMs : th::motion::ToastCloseMs;
    const float offsetPx = th::motion::ToastSlideDip * Dpi() / 96.0f;
    if (!surface_.Slide(*device_, opening, durationMs, offsetPx)) {
        phase_ = Phase::Idle;
        if (!opening) ShowWindow(hwnd_, SW_HIDE);
        return;
    }
    phase_ = phase;
    SetTimer(hwnd_, kMotionTimer, static_cast<UINT>(durationMs) + kMotionSlackMs, nullptr);
}

void ToastBanner::EndMotion() {
    KillTimer(hwnd_, kMotionTimer);
    const Phase finished = phase_;
    phase_ = Phase::Idle;
    if (finished == Phase::Closing) ShowWindow(hwnd_, SW_HIDE);
}

void ToastBanner::Paint() {
    if (!device_ || !hwnd_) return;

    RECT client{};
    GetClientRect(hwnd_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, client.right, client.bottom, Dpi())) return;
    } else if (!surface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> background, border, text, dim;
        context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());

        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT card =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), card);
        ui::StrokePill(context, border.Get(), card, kStrokeWidth);

        const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format, float top,
                                  float bottom, ID2D1Brush* brush) {
            context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format,
                              D2D1::RectF(kInsetDip, top, width - kInsetDip, bottom), brush,
                              D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        drawText(entry_.app, app_.Get(), 12.0f, 28.0f, dim.Get());
        drawText(entry_.title, title_.Get(), 29.0f, 47.0f, text.Get());
        drawText(entry_.body, body_.Get(), 48.0f, 66.0f, dim.Get());
    });
}

LRESULT CALLBACK ToastBanner::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    ToastBanner* self = nullptr;
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<ToastBanner*>(create->lpCreateParams);
        // Messages sent while the window is being created already need the handle.
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<ToastBanner*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT ToastBanner::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd_, &paint);
        EndPaint(hwnd_, &paint);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_TIMER:
        if (wParam == kMotionTimer) EndMotion();
        return 0;
    case WM_LBUTTONUP:
        // A banner on its way out is already gone as far as the user is concerned.
        if (visible_) {
            if (ownClick_) ownClick_();
            else if (onClick_) onClick_(entry_);
        }
        Dismiss();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

} // namespace bruma::shell

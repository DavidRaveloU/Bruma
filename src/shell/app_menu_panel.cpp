#include "shell/app_menu_panel.h"

#include <algorithm>

#include "core/i18n.h"
#include "core/log.h"
#include "platform/focus.h"
#include "platform/window_actions.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

using core::i18n::Tr;

namespace {

constexpr wchar_t kClassName[] = L"BrumaAppMenu";

constexpr float kRadius = 10.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kRowTextInset = 10.0f;
constexpr float kGapDip = th::BarMarginY;

const wchar_t* Label(core::WindowAction action) {
    switch (action) {
    case core::WindowAction::Minimize:
        return Tr(L"Minimize");
    case core::WindowAction::Maximize:
        return Tr(L"Maximize");
    case core::WindowAction::Restore:
        return Tr(L"Restore");
    case core::WindowAction::Close:
        return Tr(L"Close window");
    }
    return L"";
}

} // namespace

bool AppMenuPanel::Create(gfx::Device& device, HINSTANCE instance, const platform::ForegroundApp& app) {
    device_ = &device;
    app_ = &app;
    layout_ = ui::ComputePowerPanelLayout(0, false);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    if (FAILED(dwrite_->CreateTextFormat(th::UiFont, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         th::TextSize, L"en-us", label_.GetAddressOf())) ||
        FAILED(label_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) ||
        FAILED(label_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING)) ||
        FAILED(label_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP))) {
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

    // No WS_EX_NOACTIVATE: the menu is a flyout and has to take the foreground.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP,
                            kClassName, L"BrumaAppMenu", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            instance, this);
    return hwnd_ != nullptr;
}

float AppMenuPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

bool AppMenuPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_ || !app_) return false;

    target_ = app_->Window();
    if (!target_ || !IsWindow(target_)) return false;

    actions_ = core::WindowMenu(platform::ReadWindowTraits(target_));
    layout_ = ui::ComputePowerPanelLayout(static_cast<int>(actions_.size()), false);
    hover_ = -1;

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    int left = iconPx.left;
    int top = barPx.bottom + px(kGapDip);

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

    motion_.Cancel(hwnd_);
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx, SWP_NOACTIVATE);
    Paint();
    motion_.Prepare(*device_, surface_, PanelMotion::PivotFor(iconPx, left, widthPx));
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // Taking the foreground is what closes the menu on a click outside and routes
    // Escape to it (see platform/focus.h).
    platform::BringToFront(hwnd_);
    visible_ = surface_.Valid();
    if (visible_) motion_.Open(hwnd_, *device_, surface_);
    return visible_;
}

void AppMenuPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
}

void AppMenuPanel::Run(int row) {
    if (row < 0 || row >= static_cast<int>(actions_.size())) return;
    const core::WindowAction action = actions_[static_cast<size_t>(row)];
    // Closed first, so the foreground goes back to the window the action is for.
    Hide();
    if (!platform::PerformWindowAction(target_, action)) {
        core::Log(L"app menu: the window refused %ls", Label(action));
    }
}

void AppMenuPanel::Paint() {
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
        ComPtr<ID2D1SolidColorBrush> background, border, dim, text, hover;
        context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());

        // Half the stroke would be clipped if the border sat on the surface edge.
        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT panel =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        for (size_t i = 0; i < layout_.rows.size() && i < actions_.size(); ++i) {
            const D2D1_RECT_F& row = layout_.rows[i];
            const bool hot = hover_ == static_cast<int>(i);
            if (hot) ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
            const wchar_t* label = Label(actions_[i]);
            context->DrawText(label, static_cast<UINT32>(std::wcslen(label)), label_.Get(),
                              D2D1::RectF(row.left + kRowTextInset, row.top,
                                          row.right - kRowTextInset, row.bottom),
                              hot ? text.Get() : dim.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    });
}

LRESULT CALLBACK AppMenuPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<AppMenuPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<AppMenuPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT AppMenuPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
    const float scale = 96.0f / Dpi();
    const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * scale;
    const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * scale;

    switch (message) {
    case WM_TIMER:
        if (motion_.OnTimer(hwnd_, wParam)) return 0;
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd_, &paint);
        EndPaint(hwnd_, &paint);
        return 0;
    }
    case WM_ACTIVATE:
        // Losing activation is the click-away: the menu has no other close.
        if (LOWORD(wParam) == WA_INACTIVE) Hide();
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            Hide();
            return 0;
        }
        break;
    case WM_LBUTTONDOWN: {
        const int hit = layout_.RowAt(xDip, yDip);
        if (hit < 0) break;
        Run(hit);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!trackingLeave_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            trackingLeave_ = TrackMouseEvent(&track) != FALSE;
        }
        const int hit = layout_.RowAt(xDip, yDip);
        if (hit != hover_) {
            hover_ = hit;
            Paint();
        }
        break;
    }
    case WM_MOUSELEAVE:
        trackingLeave_ = false;
        if (hover_ != -1) {
            hover_ = -1;
            Paint();
        }
        return 0;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd_, nullptr, target->left, target->top, target->right - target->left,
                     target->bottom - target->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (device_) surface_.Detach(*device_);
        Paint();
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

} // namespace bruma::shell

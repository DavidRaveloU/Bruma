#include "shell/input_panel.h"

#include <algorithm>

#include "core/i18n.h"
#include "platform/app_launch.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

using core::i18n::Tr;
using core::i18n::TrMark;

namespace {

constexpr wchar_t kClassName[] = L"BrumaInput";
constexpr const wchar_t* kSettingsLabel = TrMark(L"Language settings\u2026");
constexpr wchar_t kSettingsPage[] = L"ms-settings:regionlanguage";

constexpr float kRadius = 10.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kRowTextInset = 10.0f;
constexpr float kTickWidth = 18.0f;
constexpr float kGapDip = th::BarMarginY;

} // namespace

bool InputPanel::Create(gfx::Device& device, HINSTANCE instance) {
    device_ = &device;
    layout_ = ui::ComputePowerPanelLayout(1, false);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    const auto make = [&](const wchar_t* font, float size, DWRITE_TEXT_ALIGNMENT align,
                          ComPtr<IDWriteTextFormat>& out) {
        return SUCCEEDED(dwrite_->CreateTextFormat(font, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                   size, L"en-us", out.GetAddressOf())) &&
               SUCCEEDED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) &&
               SUCCEEDED(out->SetTextAlignment(align)) &&
               SUCCEEDED(out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
    };
    if (!make(th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING, label_) ||
        !make(th::IconFont, th::IconSize, DWRITE_TEXT_ALIGNMENT_CENTER, icons_)) {
        return false;
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    // No WS_EX_NOACTIVATE: the panel is a flyout and has to take the foreground.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, kClassName,
                            L"BrumaInput", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd_ != nullptr;
}

float InputPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

bool InputPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    // Asked at each opening: layouts are added and removed in Windows' settings.
    target_ = GetForegroundWindow();
    layouts_ = platform::InputLayouts(target_);
    layout_ = ui::ComputePowerPanelLayout(static_cast<int>(layouts_.size()) + 1, false);
    hover_ = -1;

    const auto px = [dpi](float dip) { return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96); };
    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    // Centred under the icon, as the volume and network panels are.
    int left = (iconPx.left + iconPx.right) / 2 - widthPx / 2;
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
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    platform::BringToFront(hwnd_);
    visible_ = surface_.Valid();
    if (visible_) motion_.Open(hwnd_, *device_, surface_);
    return visible_;
}

void InputPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
}

void InputPanel::Choose(int row) {
    if (row < 0 || row > static_cast<int>(layouts_.size())) return;
    // Closed first, so the foreground goes back to the window the layout is meant for.
    Hide();
    if (row == static_cast<int>(layouts_.size())) {
        platform::OpenSettingsPage(kSettingsPage);
        return;
    }
    if (target_) SetForegroundWindow(target_);
    platform::SwitchInputLayout(target_, layouts_[static_cast<size_t>(row)].handle);
}

void InputPanel::Paint() {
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
        ComPtr<ID2D1SolidColorBrush> background, border, accent, dim, text, hover;
        context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());

        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT panel =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        for (size_t i = 0; i < layout_.rows.size(); ++i) {
            const D2D1_RECT_F& row = layout_.rows[i];
            const bool hot = hover_ == static_cast<int>(i);
            if (hot) ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
            const bool isLayout = i < layouts_.size();
            const std::wstring label = isLayout ? layouts_[i].name : std::wstring(Tr(kSettingsLabel));
            context->DrawText(label.c_str(), static_cast<UINT32>(label.size()), label_.Get(),
                              D2D1::RectF(row.left + kRowTextInset, row.top,
                                          row.right - kRowTextInset - kTickWidth, row.bottom),
                              hot ? text.Get() : dim.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            if (isLayout && layouts_[i].active) {
                ui::DrawGlyph(context, th::glyph::Check, icons_.Get(), accent.Get(),
                              D2D1::RectF(row.right - kRowTextInset - kTickWidth, row.top,
                                          row.right - kRowTextInset, row.bottom));
            }
        }
    });
}

LRESULT CALLBACK InputPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<InputPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<InputPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT InputPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
        // Losing activation is the click-away: the panel has no other close.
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
        Choose(hit);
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

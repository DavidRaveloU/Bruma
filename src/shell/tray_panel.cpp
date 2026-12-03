#include "shell/tray_panel.h"

#include <algorithm>
#include <cwchar>

#include "core/i18n.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

using core::i18n::Tr;

namespace {

constexpr wchar_t kClassName[] = L"BrumaTray";

constexpr float kRadius = 10.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kGapDip = th::BarMarginY;

} // namespace

bool TrayPanel::Create(gfx::Device& device, HINSTANCE instance) {
    device_ = &device;
    layout_ = ui::ComputeTrayPanelLayout(0);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    const auto make = [&](const wchar_t* family, float size, DWRITE_TEXT_ALIGNMENT align,
                          ComPtr<IDWriteTextFormat>& out) {
        return SUCCEEDED(dwrite_->CreateTextFormat(
                   family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                   DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", out.GetAddressOf())) &&
               SUCCEEDED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) &&
               SUCCEEDED(out->SetTextAlignment(align)) &&
               SUCCEEDED(out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
    };
    if (!make(th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING, label_) ||
        !make(th::IconFont, th::IconSize, DWRITE_TEXT_ALIGNMENT_CENTER, glyph_)) {
        return false;
    }
    // A long name is cut with an ellipsis rather than running under the switch.
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    ComPtr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(label_.Get(), ellipsis.GetAddressOf()))) {
        label_->SetTrimming(&trimming, ellipsis.Get());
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

    // No WS_EX_NOACTIVATE: the panel is a flyout and has to take the foreground.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP,
                            kClassName, L"BrumaTray", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            instance, this);
    return hwnd_ != nullptr;
}

float TrayPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

void TrayPanel::Relayout() {
    layout_ = ui::ComputeTrayPanelLayout(static_cast<int>(entries_.size()));
    const float scale = Dpi() / 96.0f;
    // The top-left stays put, so the panel grows and shrinks downward only.
    SetWindowPos(hwnd_, nullptr, 0, 0, static_cast<int>(layout_.widthDip * scale),
                 static_cast<int>(layout_.heightDip * scale),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void TrayPanel::Refresh() {
    if (!hwnd_) return;
    if (provider_) entries_ = provider_();
    if (!visible_) return;

    hover_ = -1;
    images_.Clear(); // a handle may now belong to another icon
    Relayout();
    Paint();
}

bool TrayPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    if (provider_) entries_ = provider_();
    images_.Clear();
    layout_ = ui::ComputeTrayPanelLayout(static_cast<int>(entries_.size()));
    hover_ = -1;

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    // Centred under the button, then pulled back inside the monitor.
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
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    platform::BringToFront(hwnd_);
    visible_ = surface_.Valid();
    if (visible_) motion_.Open(hwnd_, *device_, surface_);
    return visible_;
}

void TrayPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
}

void TrayPanel::Paint() {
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

        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT panel =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        const auto drawText = [&](const wchar_t* value, const D2D1_RECT_F& rect,
                                  ID2D1Brush* brush) {
            context->DrawText(value, static_cast<UINT32>(std::wcslen(value)), label_.Get(), rect,
                              brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };

        if (entries_.empty()) {
            drawText(Tr(L"No apps in the tray"), layout_.empty, dim.Get());
            return;
        }

        for (size_t i = 0; i < layout_.rows.size() && i < entries_.size(); ++i) {
            const ui::TrayRow& row = layout_.rows[i];
            const TrayPanelEntry& entry = entries_[i];
            const bool hot = hover_ == static_cast<int>(i);
            if (hot) ui::FillPill(context, hover.Get(), ui::RoundedRect(row.row, kRowRadius));

            if (ID2D1Bitmap* image = images_.Get(context, entry.icon)) {
                context->DrawBitmap(image, row.icon, entry.onBar ? 1.0f : 0.5f,
                                    D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            }
            drawText(entry.label.c_str(), row.label, entry.onBar || hot ? text.Get() : dim.Get());
            // Eye open: it is on the bar. Eye crossed out: it is only here.
            ui::DrawGlyph(context, entry.onBar ? th::glyph::View : th::glyph::Hide, glyph_.Get(),
                          entry.onBar ? text.Get() : dim.Get(), row.toggle);
        }
    });
}

LRESULT CALLBACK TrayPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<TrayPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<TrayPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT TrayPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
    case WM_LBUTTONUP:
    case WM_RBUTTONUP: {
        const int row = layout_.RowAt(xDip, yDip);
        if (row < 0 || row >= static_cast<int>(entries_.size())) break;
        const core::TrayId id = entries_[static_cast<size_t>(row)].id;

        // The switch only changes where the icon lives; the panel stays open so
        // several can be changed in a row.
        if (message == WM_LBUTTONUP && layout_.ToggleAt(xDip, yDip) == row) {
            if (onToggle_) onToggle_(id);
            return 0;
        }
        // Anywhere else on the row is a click on the icon itself. The panel closes
        // first so the app's window or menu can take the foreground.
        Hide();
        if (onClick_) onClick_(id, message);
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

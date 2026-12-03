#include "shell/power_panel.h"

#include <algorithm>

#include "core/i18n.h"
#include "core/log.h"
#include "platform/focus.h"
#include "platform/power.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;
using core::i18n::Tr;

namespace {

constexpr wchar_t kClassName[] = L"BrumaPower";

constexpr float kRadius = 10.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kRowTextInset = 10.0f;
constexpr float kGapDip = th::BarMarginY;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

const wchar_t* Label(core::PowerAction action) {
    switch (action) {
    case core::PowerAction::Lock:
        return Tr(L"Lock");
    case core::PowerAction::Sleep:
        return Tr(L"Sleep");
    case core::PowerAction::Hibernate:
        return Tr(L"Hibernate");
    case core::PowerAction::Restart:
        return Tr(L"Restart");
    case core::PowerAction::ShutDown:
        return Tr(L"Shut down");
    case core::PowerAction::SignOut:
        return Tr(L"Sign out");
    }
    return L"";
}

const wchar_t* Question(core::PowerAction action) {
    switch (action) {
    case core::PowerAction::Restart:
        return Tr(L"Restart your PC? Unsaved work in open apps may be lost.");
    case core::PowerAction::ShutDown:
        return Tr(L"Shut down your PC? Unsaved work in open apps may be lost.");
    case core::PowerAction::SignOut:
        return Tr(L"Sign out? Open apps will be closed.");
    default:
        return L"";
    }
}

} // namespace

bool PowerPanel::Create(gfx::Device& device, HINSTANCE instance) {
    device_ = &device;
    layout_ = ui::ComputePowerPanelLayout(0, false);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    const auto make = [&](DWRITE_TEXT_ALIGNMENT align, DWRITE_WORD_WRAPPING wrap,
                          ComPtr<IDWriteTextFormat>& out) {
        return SUCCEEDED(dwrite_->CreateTextFormat(
                   th::UiFont, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                   DWRITE_FONT_STRETCH_NORMAL, th::TextSize, L"en-us", out.GetAddressOf())) &&
               SUCCEEDED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) &&
               SUCCEEDED(out->SetTextAlignment(align)) && SUCCEEDED(out->SetWordWrapping(wrap));
    };
    if (!make(DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_WORD_WRAPPING_NO_WRAP, label_) ||
        !make(DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_WORD_WRAPPING_WRAP, center_)) {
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

    // No WS_EX_NOACTIVATE: the panel is a flyout and has to take the foreground.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP,
                            kClassName, L"BrumaPower", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            instance, this);
    return hwnd_ != nullptr;
}

float PowerPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

void PowerPanel::Relayout() {
    layout_ = ui::ComputePowerPanelLayout(static_cast<int>(actions_.size()), confirming_);
    hover_ = -1;
    const float scale = Dpi() / 96.0f;
    // The top-left stays put, so the question grows and shrinks downward only.
    SetWindowPos(hwnd_, nullptr, 0, 0, static_cast<int>(layout_.widthDip * scale),
                 static_cast<int>(layout_.heightDip * scale),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

bool PowerPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    // Hibernate can be switched on or off between openings, so ask each time.
    actions_ = core::PowerMenu(platform::HibernateAvailable());
    confirming_ = false;
    layout_ = ui::ComputePowerPanelLayout(static_cast<int>(actions_.size()), false);
    hover_ = -1;

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    int left = iconPx.right - widthPx;
    int top = barPx.bottom + px(kGapDip);

    // Keep the whole panel on the monitor that owns the bar. The question is shorter
    // than the list, so the list's height is the one to fit.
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
    // Taking the foreground is what makes the panel close on a click outside and
    // what routes Escape to it (see platform/focus.h).
    platform::BringToFront(hwnd_);
    visible_ = surface_.Valid();
    if (visible_) motion_.Open(hwnd_, *device_, surface_);
    return visible_;
}

void PowerPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
    confirming_ = false;
}

void PowerPanel::Run(core::PowerAction action) {
    // Closed first: a sleeping machine would otherwise wake with the menu still open.
    Hide();
    if (!platform::Perform(action)) core::Log(L"power: %ls was refused", Label(action));
}

void PowerPanel::Choose(int row) {
    if (row < 0 || row >= static_cast<int>(actions_.size())) return;
    const core::PowerAction action = actions_[static_cast<size_t>(row)];
    if (!core::NeedsConfirmation(action)) {
        Run(action);
        return;
    }
    pending_ = action;
    confirming_ = true;
    Relayout();
    Paint();
}

int PowerPanel::HitAt(float xDip, float yDip) const {
    if (!confirming_) return layout_.RowAt(xDip, yDip);
    if (Inside(layout_.cancel, xDip, yDip)) return 0;
    if (Inside(layout_.confirm, xDip, yDip)) return 1;
    return -1;
}

void PowerPanel::Paint() {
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
        ComPtr<ID2D1SolidColorBrush> background, border, group, accent, dim, text, hover, onAccent;
        context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::GroupBg, group.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBg, onAccent.GetAddressOf());

        // Half the stroke would be clipped if the border sat on the surface edge.
        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT panel =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        const auto drawText = [&](const wchar_t* value, IDWriteTextFormat* format,
                                  const D2D1_RECT_F& rect, ID2D1Brush* brush) {
            context->DrawText(value, static_cast<UINT32>(std::wcslen(value)), format, rect, brush,
                              D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };

        if (confirming_) {
            drawText(Question(pending_), center_.Get(), layout_.title, text.Get());

            ui::FillPill(context, hover_ == 0 ? hover.Get() : group.Get(),
                         ui::RoundedRect(layout_.cancel, kRowRadius));
            drawText(Tr(L"Cancel"), center_.Get(), layout_.cancel, text.Get());

            ui::FillPill(context, accent.Get(), ui::RoundedRect(layout_.confirm, kRowRadius));
            // Hovering darkens nothing here: the accent button already reads as the
            // default, and the pointer cursor is the feedback.
            drawText(Label(pending_), center_.Get(), layout_.confirm, onAccent.Get());
            return;
        }

        for (size_t i = 0; i < layout_.rows.size() && i < actions_.size(); ++i) {
            const D2D1_RECT_F& row = layout_.rows[i];
            const bool hot = hover_ == static_cast<int>(i);
            if (hot) ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
            drawText(Label(actions_[i]), label_.Get(),
                     D2D1::RectF(row.left + kRowTextInset, row.top, row.right - kRowTextInset,
                                 row.bottom),
                     hot ? text.Get() : dim.Get());
        }
    });
}

LRESULT CALLBACK PowerPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<PowerPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<PowerPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT PowerPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
            // Back out of the question first, then out of the panel.
            if (confirming_) {
                confirming_ = false;
                Relayout();
                Paint();
            } else {
                Hide();
            }
            return 0;
        }
        break;
    case WM_LBUTTONDOWN: {
        const int hit = HitAt(xDip, yDip);
        if (hit < 0) break;
        if (!confirming_) {
            Choose(hit);
        } else if (hit == 0) {
            confirming_ = false;
            Relayout();
            Paint();
        } else {
            Run(pending_);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!trackingLeave_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            trackingLeave_ = TrackMouseEvent(&track) != FALSE;
        }
        const int hit = HitAt(xDip, yDip);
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

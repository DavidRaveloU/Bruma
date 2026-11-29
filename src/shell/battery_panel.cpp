#include "shell/battery_panel.h"

#include <algorithm>
#include <cwchar>

#include "core/log.h"
#include "platform/focus.h"
#include "ui/battery_icon.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kClassName[] = L"BrumaBattery";

constexpr float kRadius = 10.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kGapDip = th::BarMarginY;
// The active plan's dot, as in the audio output list.
constexpr float kDotRadius = 3.0f;
constexpr float kDotColumn = 22.0f;
constexpr float kTitleSize = 18.0f;
// The plans are re-read every this many ticks (250 ms each) while the panel is open.
constexpr int kPlanTicks = 8;

bool SamePlans(const std::vector<core::PowerPlan>& a, const std::vector<core::PowerPlan>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].id != b[i].id || a[i].name != b[i].name || a[i].active != b[i].active) {
            return false;
        }
    }
    return true;
}

bool SameBattery(const core::BatteryState& a, const core::BatteryState& b) {
    return a.present == b.present && a.percent == b.percent && a.onAc == b.onAc &&
           a.charging == b.charging && a.minutesLeft == b.minutesLeft;
}

} // namespace

bool BatteryPanel::Create(gfx::Device& device, HINSTANCE instance, platform::Battery& battery) {
    device_ = &device;
    battery_ = &battery;
    layout_ = ui::ComputeBatteryPanelLayout(0);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    const auto make = [&](float size, DWRITE_FONT_WEIGHT weight, ComPtr<IDWriteTextFormat>& out) {
        return SUCCEEDED(dwrite_->CreateTextFormat(th::UiFont, nullptr, weight,
                                                   DWRITE_FONT_STYLE_NORMAL,
                                                   DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                                   out.GetAddressOf())) &&
               SUCCEEDED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) &&
               SUCCEEDED(out->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING)) &&
               SUCCEEDED(out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
    };
    if (!make(th::TextSize, DWRITE_FONT_WEIGHT_NORMAL, label_) ||
        !make(kTitleSize, DWRITE_FONT_WEIGHT_SEMI_BOLD, title_)) {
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
                            kClassName, L"BrumaBattery", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            instance, this);
    return hwnd_ != nullptr;
}

float BatteryPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

bool BatteryPanel::ReadPlans() {
    std::vector<core::PowerPlan> next = platform::ListPowerPlans();
    if (SamePlans(next, plans_)) return false;
    plans_ = std::move(next);
    return true;
}

void BatteryPanel::Relayout() {
    layout_ = ui::ComputeBatteryPanelLayout(static_cast<int>(plans_.size()));
    hover_ = -1;
    const float scale = Dpi() / 96.0f;
    // The top-left stays put, so a plan appearing grows the panel downward only.
    SetWindowPos(hwnd_, nullptr, 0, 0, static_cast<int>(layout_.widthDip * scale),
                 static_cast<int>(layout_.heightDip * scale),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

bool BatteryPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    plans_ = platform::ListPowerPlans();
    shown_ = battery_->State();
    ticks_ = 0;
    layout_ = ui::ComputeBatteryPanelLayout(static_cast<int>(plans_.size()));
    hover_ = -1;

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    // Centred under the slot, then pulled back inside the monitor.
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

void BatteryPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
}

void BatteryPanel::Tick() {
    if (!visible_) return;
    bool dirty = false;
    if (!SameBattery(shown_, battery_->State())) {
        shown_ = battery_->State();
        dirty = true;
    }
    if (++ticks_ >= kPlanTicks) {
        ticks_ = 0;
        if (ReadPlans()) {
            Relayout();
            dirty = true;
        }
    }
    if (dirty) Paint();
}

void BatteryPanel::Paint() {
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
        ComPtr<ID2D1SolidColorBrush> background, border, accent, dim, text, hover, danger;
        context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());
        context->CreateSolidColorBrush(th::Danger, danger.GetAddressOf());

        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT panel =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format,
                                  const D2D1_RECT_F& rect, ID2D1Brush* brush) {
            context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect,
                              brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };

        // Header.
        const core::BatteryState display = core::BatteryForDisplay(shown_);
        ui::DrawBatteryIcon(context, layout_.icon, display, text.Get(), accent.Get(), danger.Get(),
                            background.Get());
        drawText(core::BatteryTitle(display), title_.Get(), layout_.title, text.Get());
        drawText(core::BatteryStatus(shown_), label_.Get(), layout_.status, dim.Get());

        // The plans.
        for (size_t i = 0; i < layout_.rows.size() && i < plans_.size(); ++i) {
            const D2D1_RECT_F& row = layout_.rows[i];
            const core::PowerPlan& plan = plans_[i];
            const bool hot = hover_ == static_cast<int>(i);
            if (hot) ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
            if (plan.active) {
                ui::DrawDot(context, accent.Get(),
                            D2D1::Point2F(row.left + kDotColumn * 0.5f, (row.top + row.bottom) * 0.5f),
                            kDotRadius);
            }
            drawText(plan.name, label_.Get(),
                     D2D1::RectF(row.left + kDotColumn, row.top, row.right - 8.0f, row.bottom),
                     plan.active || hot ? text.Get() : dim.Get());
        }
    });
}

LRESULT CALLBACK BatteryPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<BatteryPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<BatteryPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT BatteryPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
        const int row = layout_.RowAt(xDip, yDip);
        if (row < 0 || row >= static_cast<int>(plans_.size())) break;
        if (plans_[static_cast<size_t>(row)].active) return 0;
        if (!platform::ActivatePowerPlan(plans_[static_cast<size_t>(row)].id)) {
            core::Log(L"battery: could not switch plan");
            return 0;
        }
        // Read back, so the dot only moves when Windows really switched.
        ReadPlans();
        Paint();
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

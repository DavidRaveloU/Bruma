#include "shell/calendar_panel.h"

#include <algorithm>
#include <cstdlib>
#include <string>

#include "core/i18n.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;
using core::i18n::Format;
using core::i18n::Tr;

namespace {

constexpr wchar_t kClassName[] = L"BrumaCalendar";

constexpr float kRadius = 10.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kCellRadius = 8.0f;
constexpr float kCellInset = 2.0f;
constexpr float kTodayRingWidth = 1.5f;
constexpr float kGapDip = th::BarMarginY;
constexpr float kTitleSize = 14.0f;
constexpr float kCellSize = 13.0f;
constexpr int kWheelNotch = 120;

core::Date LocalToday() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return core::Date{now.wYear, now.wMonth, now.wDay};
}

// The weekday the user's calendar starts its weeks on. Windows counts 0 = Monday ..
// 6 = Sunday; the model counts 0 = Sunday.
int LocaleFirstDay() {
    DWORD value = 0;
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK | LOCALE_RETURN_NUMBER,
                        reinterpret_cast<LPWSTR>(&value), sizeof(value) / sizeof(wchar_t)) == 0) {
        return 0;
    }
    return static_cast<int>((value + 1) % 7);
}

bool SameHit(const ui::CalendarHit& a, const ui::CalendarHit& b) {
    return a.target == b.target && a.index == b.index;
}

bool YearValid(int year) { return year >= core::kMinYear && year <= core::kMaxYear; }

D2D1_RECT_F Deflate(const D2D1_RECT_F& r, float by) {
    return D2D1::RectF(r.left + by, r.top + by, r.right - by, r.bottom - by);
}

} // namespace

bool CalendarPanel::Create(gfx::Device& device, HINSTANCE instance) {
    device_ = &device;
    layout_ = ui::ComputeCalendarLayout(core::CalendarView::Days);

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
               SUCCEEDED(out->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER)) &&
               SUCCEEDED(out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
    };
    if (!make(kCellSize, DWRITE_FONT_WEIGHT_NORMAL, cell_) ||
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
                            kClassName, L"BrumaCalendar", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            instance, this);
    return hwnd_ != nullptr;
}

float CalendarPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

bool CalendarPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    firstDay_ = LocaleFirstDay();
    state_.Reset(LocalToday());
    layout_ = ui::ComputeCalendarLayout(state_.view);
    hover_ = {};
    wheel_ = 0;

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    // Centred under the clock, then pulled back inside the monitor.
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

void CalendarPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
}

void CalendarPanel::Tick() {
    if (!visible_) return;
    const core::Date now = LocalToday();
    if (now != state_.today) {
        state_.SetToday(now);
        Paint();
    }
}

void CalendarPanel::Refresh() {
    layout_ = ui::ComputeCalendarLayout(state_.view);
    hover_ = {};
    Paint();
}

void CalendarPanel::Click(const ui::CalendarHit& hit) {
    using ui::CalendarTarget;
    switch (hit.target) {
    case CalendarTarget::PrevYear: state_.StepYear(-1); break;
    case CalendarTarget::NextYear: state_.StepYear(1); break;
    case CalendarTarget::Prev: state_.Step(-1); break;
    case CalendarTarget::Next: state_.Step(1); break;
    case CalendarTarget::Title: state_.ZoomOut(); break;
    case CalendarTarget::Today: state_.Reset(state_.today); break;
    case CalendarTarget::Cell:
        if (state_.view == core::CalendarView::Days) {
            const auto grid = core::MonthGrid(state_.year, state_.month, firstDay_);
            state_.PickDate(grid[static_cast<size_t>(hit.index)].date);
        } else if (state_.view == core::CalendarView::Months) {
            state_.PickMonth(hit.index + 1);
        } else {
            const int year = state_.YearPageStart() + hit.index;
            if (!YearValid(year)) return;
            state_.PickYear(year);
        }
        break;
    case CalendarTarget::None: return;
    }
    Refresh();
}

bool CalendarPanel::Key(WPARAM key) {
    const bool control = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool days = state_.view == core::CalendarView::Days;
    switch (key) {
    case VK_LEFT: if (days) state_.MoveSelection(-1); else state_.Step(-1); break;
    case VK_RIGHT: if (days) state_.MoveSelection(1); else state_.Step(1); break;
    case VK_UP: if (days) state_.MoveSelection(-7); else state_.Step(-1); break;
    case VK_DOWN: if (days) state_.MoveSelection(7); else state_.Step(1); break;
    case VK_PRIOR: if (control) state_.StepYear(-1); else state_.Step(-1); break;
    case VK_NEXT: if (control) state_.StepYear(1); else state_.Step(1); break;
    case VK_HOME: state_.Reset(state_.today); break;
    default: return false;
    }
    Refresh();
    return true;
}

void CalendarPanel::Wheel(int delta, bool control) {
    wheel_ += delta;
    bool moved = false;
    while (std::abs(wheel_) >= kWheelNotch) {
        // Wheel up goes back in time, like scrolling a page up.
        const int direction = wheel_ > 0 ? -1 : 1;
        wheel_ += wheel_ > 0 ? -kWheelNotch : kWheelNotch;
        if (control) state_.StepYear(direction);
        else state_.Step(direction);
        moved = true;
    }
    if (moved) Refresh();
}

void CalendarPanel::Paint() {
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

        const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format,
                                  const D2D1_RECT_F& rect, ID2D1Brush* brush) {
            context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect,
                              brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        const auto hovered = [&](ui::CalendarTarget target, int index = -1) {
            return hover_.target == target && hover_.index == index;
        };
        const auto lit = [&](const D2D1_RECT_F& rect, bool on) {
            if (on) ui::FillPill(context, hover.Get(), ui::RoundedRect(rect, kCellRadius));
        };

        using ui::CalendarTarget;
        const bool days = state_.view == core::CalendarView::Days;

        // Header: arrows (a year at a time only on the days page) and the title.
        const auto arrow = [&](const D2D1_RECT_F& rect, const wchar_t* glyph, CalendarTarget t) {
            lit(Deflate(rect, 1.0f), hovered(t));
            drawText(glyph, title_.Get(), rect, hovered(t) ? text.Get() : dim.Get());
        };
        if (days) {
            arrow(layout_.prevYear, L"«", CalendarTarget::PrevYear);
            arrow(layout_.nextYear, L"»", CalendarTarget::NextYear);
        }
        arrow(layout_.prev, L"‹", CalendarTarget::Prev);
        arrow(layout_.next, L"›", CalendarTarget::Next);

        std::wstring title;
        if (days) {
            title = Format(Tr(L"{0} {1}"), {core::MonthName(state_.month), std::to_wstring(state_.year)});
        } else if (state_.view == core::CalendarView::Months) {
            title = std::to_wstring(state_.year);
        } else {
            title = std::to_wstring(state_.YearPageStart() + 1) + L" – " +
                    std::to_wstring(state_.YearPageStart() + 10);
        }
        // The title is a button until there is nowhere left to zoom out to.
        const bool zoomable = state_.view != core::CalendarView::Years;
        lit(Deflate(layout_.title, 1.0f), zoomable && hovered(CalendarTarget::Title));
        drawText(title, title_.Get(), layout_.title, text.Get());

        // Cells. A selected one is filled with the accent, today is ringed.
        const auto cell = [&](int index, const std::wstring& label, bool dimmed, bool selected,
                              bool isToday) {
            const D2D1_RECT_F rect = Deflate(layout_.CellRect(index), kCellInset);
            const D2D1_ROUNDED_RECT shape = ui::RoundedRect(rect, kCellRadius);
            lit(rect, !selected && hovered(CalendarTarget::Cell, index));
            if (selected) ui::FillPill(context, accent.Get(), shape);
            if (isToday) ui::StrokePill(context, accent.Get(), shape, kTodayRingWidth);
            drawText(label, cell_.Get(), rect,
                     selected ? background.Get() : (dimmed ? dim.Get() : text.Get()));
        };

        if (days) {
            for (int column = 0; column < 7; ++column) {
                drawText(core::WeekdayShort((firstDay_ + column) % 7), cell_.Get(),
                         layout_.WeekdayRect(column), dim.Get());
            }
            const auto grid = core::MonthGrid(state_.year, state_.month, firstDay_);
            for (int i = 0; i < 42; ++i) {
                const core::GridCell& c = grid[static_cast<size_t>(i)];
                cell(i, std::to_wstring(c.date.day), !c.inMonth, c.date == state_.selected,
                     c.date == state_.today);
            }
        } else if (state_.view == core::CalendarView::Months) {
            for (int i = 0; i < 12; ++i) {
                const bool isToday = state_.year == state_.today.year && i + 1 == state_.today.month;
                const bool selected = state_.year == state_.selected.year && i + 1 == state_.selected.month;
                cell(i, core::MonthShort(i + 1), false, selected, isToday);
            }
        } else {
            for (int i = 0; i < 12; ++i) {
                const int year = state_.YearPageStart() + i;
                if (!YearValid(year)) continue;
                // The first and last cell belong to the neighbouring decades.
                cell(i, std::to_wstring(year), i == 0 || i == 11, year == state_.selected.year,
                     year == state_.today.year);
            }
        }

        // Footer.
        lit(layout_.today, hovered(CalendarTarget::Today));
        drawText(Tr(L"Today"), cell_.Get(), layout_.today,
                 hovered(CalendarTarget::Today) ? text.Get() : dim.Get());
    });
}

LRESULT CALLBACK CalendarPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<CalendarPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<CalendarPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT CalendarPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
        if (Key(wParam)) return 0;
        break;
    case WM_LBUTTONDOWN:
        Click(layout_.At(xDip, yDip));
        return 0;
    case WM_MOUSEWHEEL:
        Wheel(GET_WHEEL_DELTA_WPARAM(wParam), (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) != 0);
        return 0;
    case WM_MOUSEMOVE: {
        if (!trackingLeave_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            trackingLeave_ = TrackMouseEvent(&track) != FALSE;
        }
        const ui::CalendarHit hit = layout_.At(xDip, yDip);
        if (!SameHit(hit, hover_)) {
            hover_ = hit;
            Paint();
        }
        break;
    }
    case WM_MOUSELEAVE:
        trackingLeave_ = false;
        if (hover_.target != ui::CalendarTarget::None) {
            hover_ = {};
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

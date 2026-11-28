#include "shell/popup_menu.h"

#include <d2d1_3.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>

#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/focus.h"
#include "shell/panel_motion.h"
#include "ui/glass.h"
#include "ui/menu_layout.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

namespace {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

constexpr wchar_t kClassName[] = L"BrumaPopupMenu";
// Room around the glass for its shadow, inside the window.
constexpr float kShadowDip = 20.0f;
constexpr D2D1_COLOR_F kDanger = {1.0f, 0.46f, 0.46f, 1.0f};
constexpr float kIconColDip = 26.0f;  // room for a row's glyph
constexpr float kHintGapDip = 24.0f;  // between a label and its hotkey
constexpr float kTickColDip = 22.0f;  // room for the tick of a checked row

} // namespace

struct PopupMenu::Impl {
    gfx::Device* device = nullptr;
    HWND hwnd = nullptr;
    gfx::Surface surface;
    PanelMotion motion;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> format;
    ComPtr<IDWriteTextFormat> iconFormat;
    bool hasIcons = false;
    bool hasTicks = false;
    bool compact = false;

    float Inset() const { return compact ? ui::kMenuCompactInsetDip : ui::kMenuInsetDip; }
    float PanelRadius() const { return compact ? ui::kMenuCompactRadiusDip : ui::kMenuRadiusDip; }
    float RowRadius() const { return compact ? ui::kMenuCompactRowRadiusDip : ui::kMenuRowRadiusDip; }
    float IconCol() const { return compact ? 22.0f : kIconColDip; }

    std::vector<MenuItem> items;
    std::vector<ui::MenuRowSpec> specs;
    ui::MenuLayout layout;
    std::function<void(int)> onChoose;
    int hover = -1; // by mouse or by keys
    bool visible = false;
    bool tracking = false;
    float scroll = 0.0f;  // DIPs the rows are moved up by when the list is taller than the screen
    float viewDip = 0.0f; // the height of the panel on screen, at most the full layout height

    float Dpi() const {
        const UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 0;
        return dpi ? static_cast<float>(dpi) : 96.0f;
    }
    int Px(float dip) const { return static_cast<int>(std::lround(dip * Dpi() / 96.0f)); }

    bool Create(HINSTANCE instance);
    bool Prepare(std::vector<MenuItem> newItems, std::function<void(int)> callback, const RECT& monitor);
    float RowH() const { return compact ? ui::kMenuCompactRowHDip : ui::kMenuRowHDip; }
    void ScrollTo(float dip) { scroll = std::clamp(dip, 0.0f, std::max(0.0f, layout.heightDip - viewDip)); }
    void KeepVisible(int row);
    // The row under a point of the panel; the shadow around it is not a row, whatever the scroll.
    int RowAtPoint(float xDip, float yDip) const {
        return yDip < 0.0f || yDip >= viewDip ? -1 : layout.RowAt(xDip, yDip + scroll);
    }
    void Paint();
    void Hide();
    void Choose(int row);
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
};

bool PopupMenu::Impl::Create(HINSTANCE instance) {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite.GetAddressOf()))) ||
        FAILED(dwrite->CreateTextFormat(th::UiFont, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, compact ? 12.0f : 13.5f, L"en-us", format.GetAddressOf())) ||
        FAILED(format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) ||
        FAILED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) ||
        FAILED(dwrite->CreateTextFormat(th::IconFont, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, compact ? 13.0f : 15.0f, L"en-us", iconFormat.GetAddressOf())) ||
        FAILED(iconFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) ||
        FAILED(iconFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER))) {
        return false;
    }
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    // No WS_EX_NOACTIVATE: the menu takes the foreground, which is what closes it on a click elsewhere.
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, kClassName, L"BrumaPopupMenu",
                           WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd != nullptr;
}

void PopupMenu::Impl::Hide() {
    if (!visible) return;
    visible = false;
    if (!motion.Close(hwnd, *device, surface)) ShowWindow(hwnd, SW_HIDE);
}

// Closed first, so the foreground goes back to the app before the action runs.
void PopupMenu::Impl::Choose(int row) {
    if (row < 0 || row >= static_cast<int>(items.size()) || !specs[static_cast<size_t>(row)].selectable()) return;
    const int id = items[static_cast<size_t>(row)].id;
    std::function<void(int)> callback = std::move(onChoose);
    onChoose = nullptr;
    Hide();
    if (callback) callback(id);
}

void PopupMenu::Impl::Paint() {
    if (!device || !hwnd) return;
    RECT client{};
    GetClientRect(hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    if (!surface.Valid()) {
        if (!surface.Attach(*device, hwnd, client.right, client.bottom, Dpi())) return;
    } else if (!surface.Resize(*device, client.right, client.bottom)) {
        return;
    }

    surface.Draw(*device, [&](ID2D1DeviceContext* context, float width, float height) {
        const float o = kShadowDip;
        const D2D1_RECT_F panel = D2D1::RectF(o, o, width - o, height - o);
        ui::DrawGlassShadow(context, panel, PanelRadius(), 0.03f, 8.0f);
        ui::DrawGlass(context, panel, PanelRadius());

        ComPtr<ID2D1SolidColorBrush> text, dim, wash, line, danger, dangerWash, accent;
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.94f), text.GetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.34f), dim.GetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.10f), wash.GetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.12f), line.GetAddressOf());
        context->CreateSolidColorBrush(kDanger, danger.GetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 0.46f, 0.46f, 0.14f), dangerWash.GetAddressOf());

        context->PushAxisAlignedClip(panel, D2D1_ANTIALIAS_MODE_ALIASED);
        for (size_t i = 0; i < items.size() && i < layout.rows.size(); ++i) {
            const D2D1_RECT_F row = D2D1::RectF(layout.rows[i].left + o, layout.rows[i].top + o - scroll, layout.rows[i].right + o,
                                                layout.rows[i].bottom + o - scroll);
            if (row.bottom < panel.top || row.top > panel.bottom) continue;
            if (items[i].separator) {
                const float y = (row.top + row.bottom) / 2.0f;
                context->DrawLine(D2D1::Point2F(row.left + Inset(), y), D2D1::Point2F(row.right - Inset(), y),
                                  line.Get(), 1.0f);
                continue;
            }
            const bool hot = hover == static_cast<int>(i);
            if (hot) ui::FillPill(context, items[i].danger ? dangerWash.Get() : wash.Get(), ui::RoundedRect(row, RowRadius()));
            ID2D1Brush* ink = !items[i].enabled ? dim.Get() : items[i].danger ? static_cast<ID2D1Brush*>(danger.Get()) : text.Get();
            const float inset = Inset();
            const float labelLeft = row.left + inset + (hasIcons ? IconCol() : 0.0f);
            if (!items[i].glyph.empty()) {
                context->DrawText(items[i].glyph.c_str(), static_cast<UINT32>(items[i].glyph.size()), iconFormat.Get(),
                                  D2D1::RectF(row.left + inset - 2.0f, row.top, row.left + inset + IconCol() - 6.0f, row.bottom),
                                  items[i].checked ? static_cast<ID2D1Brush*>(accent.Get()) : ink, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
            const float right = row.right - inset - (hasTicks ? kTickColDip : 0.0f);
            if (!items[i].hint.empty()) {
                format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
                context->DrawText(items[i].hint.c_str(), static_cast<UINT32>(items[i].hint.size()), format.Get(),
                                  D2D1::RectF(labelLeft, row.top, right, row.bottom), dim.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
            }
            context->DrawText(items[i].label.c_str(), static_cast<UINT32>(items[i].label.size()), format.Get(),
                              D2D1::RectF(labelLeft, row.top, right, row.bottom), ink, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            if (items[i].checked) { // a tick at the far edge
                context->DrawText(L"", 1, iconFormat.Get(), D2D1::RectF(row.right - inset - 16.0f, row.top, row.right - inset + 2.0f, row.bottom),
                                  accent.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
        context->PopAxisAlignedClip();
    });
}

LRESULT CALLBACK PopupMenu::Impl::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* self = static_cast<Impl*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        self->hwnd = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, wParam, lParam);

    const float scale = 96.0f / self->Dpi();
    const float xDip = GET_X_LPARAM(lParam) * scale - kShadowDip;
    const float yDip = GET_Y_LPARAM(lParam) * scale - kShadowDip;

    switch (message) {
    case WM_TIMER:
        if (self->motion.OnTimer(window, wParam)) return 0;
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(window, &paint);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_ACTIVATE:
        // Losing activation is the click-away: the menu has no other way to close.
        if (LOWORD(wParam) == WA_INACTIVE) self->Hide();
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            self->Hide();
            return 0;
        }
        if (wParam == VK_UP || wParam == VK_DOWN) {
            self->hover = ui::NextSelectable(self->specs, self->hover, wParam == VK_DOWN ? 1 : -1);
            self->KeepVisible(self->hover);
            self->Paint();
            return 0;
        }
        if (wParam == VK_RETURN || wParam == VK_SPACE) {
            self->Choose(self->hover);
            return 0;
        }
        break;
    case WM_MOUSEMOVE: {
        if (!self->tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            self->tracking = TrackMouseEvent(&track) != FALSE;
        }
        const int row = self->RowAtPoint(xDip, yDip);
        if (row != self->hover) {
            self->hover = row;
            self->Paint();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        self->tracking = false;
        if (self->hover != -1) {
            self->hover = -1;
            self->Paint();
        }
        return 0;
    case WM_MOUSEWHEEL: {
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}; // screen coordinates, unlike the other mouse messages
        ScreenToClient(window, &at);
        self->ScrollTo(self->scroll - static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA * self->RowH() * 2.0f);
        self->hover = self->RowAtPoint(at.x * scale - kShadowDip, at.y * scale - kShadowDip);
        self->Paint();
        return 0;
    }
    case WM_LBUTTONUP:
        self->Choose(self->RowAtPoint(xDip, yDip));
        return 0;
    case WM_DPICHANGED:
        self->Hide();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

PopupMenu::PopupMenu() : impl_(std::make_unique<Impl>()) {}

PopupMenu::~PopupMenu() { Destroy(); }

bool PopupMenu::Create(HINSTANCE instance, gfx::Device& device, bool compact) {
    impl_->device = &device;
    impl_->compact = compact;
    if (impl_->hwnd) return true;
    return impl_->Create(instance);
}

void PopupMenu::Destroy() {
    if (!impl_->hwnd) return;
    impl_->visible = false;
    impl_->motion.Cancel(impl_->hwnd);
    impl_->surface.Detach(*impl_->device);
    DestroyWindow(impl_->hwnd);
    impl_->hwnd = nullptr;
}

// Lays the rows out and sizes the window to them; false when there is nothing to show.
// Scrolls just enough to bring a row into the panel.
void PopupMenu::Impl::KeepVisible(int row) {
    if (row < 0 || row >= static_cast<int>(layout.rows.size())) return;
    const ui::MenuLayout& l = layout;
    if (l.rows[static_cast<size_t>(row)].top < scroll) ScrollTo(l.rows[static_cast<size_t>(row)].top - RowH() / 2.0f);
    else if (l.rows[static_cast<size_t>(row)].bottom > scroll + viewDip) ScrollTo(l.rows[static_cast<size_t>(row)].bottom - viewDip + RowH() / 2.0f);
}

bool PopupMenu::Impl::Prepare(std::vector<MenuItem> newItems, std::function<void(int)> callback, const RECT& monitor) {
    Impl& m = *this;
    if (!m.hwnd || !m.device || newItems.empty()) return false;
    m.items = std::move(newItems);
    m.onChoose = std::move(callback);
    m.specs.clear();
    m.hasIcons = m.hasTicks = false;
    const auto measure = [&](const std::wstring& s) {
        ComPtr<IDWriteTextLayout> measured;
        DWRITE_TEXT_METRICS metrics{};
        if (!s.empty() &&
            SUCCEEDED(m.dwrite->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), m.format.Get(), 1000.0f, 40.0f,
                                                 measured.GetAddressOf())) &&
            SUCCEEDED(measured->GetMetrics(&metrics))) {
            return metrics.widthIncludingTrailingWhitespace;
        }
        return 0.0f;
    };
    float labelWidth = 0.0f, hintWidth = 0.0f;
    for (const MenuItem& item : m.items) {
        ui::MenuRowSpec spec;
        spec.separator = item.separator;
        spec.enabled = item.enabled;
        m.specs.push_back(spec);
        if (item.separator) continue;
        m.hasIcons = m.hasIcons || !item.glyph.empty();
        m.hasTicks = m.hasTicks || item.checked;
        labelWidth = std::max(labelWidth, measure(item.label));
        hintWidth = std::max(hintWidth, measure(item.hint));
    }
    const float textWidth = labelWidth + (hintWidth > 0.0f ? (m.compact ? 16.0f : kHintGapDip) + hintWidth : 0.0f) +
                            (m.hasIcons ? m.IconCol() : 0.0f) + (m.hasTicks ? (m.compact ? 16.0f : kTickColDip) : 0.0f);
    m.layout = ui::ComputeMenuLayout(m.specs, textWidth, m.compact);
    m.hover = -1;
    // A list taller than the screen scrolls inside a panel that fits it.
    const float roomDip = static_cast<float>(monitor.bottom - monitor.top - 2 * m.Px(8.0f)) * 96.0f / m.Dpi() - 2.0f * kShadowDip;
    m.viewDip = std::min(m.layout.heightDip, std::max(roomDip, 3.0f * m.RowH()));
    m.scroll = 0.0f;
    return true;
}

void PopupMenu::ShowAt(std::vector<MenuItem> items, const RECT& anchor, const RECT& monitor, std::function<void(int)> onChoose,
                       bool preferAbove, bool alignRight, int maxRows) {
    Impl& m = *impl_;
    if (!m.Prepare(std::move(items), std::move(onChoose), monitor)) return;
    // A long list stays a fixed height whatever the screen: past `maxRows` rows it scrolls.
    if (maxRows > 0) m.viewDip = std::min(m.viewDip, maxRows * m.RowH() + 2.0f * (m.compact ? ui::kMenuCompactPadDip : ui::kMenuPadDip));
    const int width = m.Px(m.layout.widthDip + 2.0f * kShadowDip);
    const int shadow = m.Px(kShadowDip);
    const int margin = m.Px(8.0f);
    const int gap = m.Px(4.0f);
    int height = m.Px(m.viewDip + 2.0f * kShadowDip);
    // Too tall for either side of the anchor: shrink the panel to the roomier side and let the rows scroll.
    const int roomBelow = static_cast<int>(monitor.bottom) - margin - (static_cast<int>(anchor.bottom) + gap);
    const int roomAbove = static_cast<int>(anchor.top) - gap - (static_cast<int>(monitor.top) + margin);
    if (height - 2 * shadow > roomBelow && height - 2 * shadow > roomAbove) {
        const int room = std::max(roomBelow, roomAbove);
        m.viewDip = std::clamp(static_cast<float>(room) * 96.0f / m.Dpi(), 3.0f * m.RowH(), m.viewDip);
        height = m.Px(m.viewDip + 2.0f * kShadowDip);
    }
    const int wanted = alignRight ? static_cast<int>(anchor.right) - width + shadow : static_cast<int>(anchor.left) - shadow;
    const int left = std::clamp(wanted, static_cast<int>(monitor.left) + margin - shadow,
                                std::max(static_cast<int>(monitor.left) + margin - shadow,
                                         static_cast<int>(monitor.right) - margin - width + shadow));
    const int below = anchor.bottom + gap - shadow;
    const int above = anchor.top - gap - height + shadow;
    const bool fitsBelow = below + height - shadow <= monitor.bottom - margin;
    const bool fitsAbove = above + shadow >= monitor.top + margin;
    int top = (preferAbove ? !fitsAbove : fitsBelow) ? below : above;
    top = std::max(static_cast<int>(monitor.top) + margin - shadow, top);

    m.motion.Cancel(m.hwnd);
    SetWindowPos(m.hwnd, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE);
    m.Paint();
    m.motion.Prepare(*m.device, m.surface, 0.5f);
    SetWindowPos(m.hwnd, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    platform::BringToFront(m.hwnd);
    m.visible = m.surface.Valid();
    if (m.visible) m.motion.Open(m.hwnd, *m.device, m.surface);
}

void PopupMenu::ShowAbove(std::vector<MenuItem> items, int anchorX, int bottomY, const RECT& monitor,
                          std::function<void(int)> onChoose) {
    Impl& m = *impl_;
    if (!m.Prepare(std::move(items), std::move(onChoose), monitor)) return;

    const int width = m.Px(m.layout.widthDip + 2.0f * kShadowDip);
    const int height = m.Px(m.viewDip + 2.0f * kShadowDip);
    const int margin = m.Px(8.0f);
    const int left = std::clamp(anchorX - width / 2, static_cast<int>(monitor.left) + margin,
                                std::max(static_cast<int>(monitor.left) + margin, static_cast<int>(monitor.right) - margin - width));
    const int top = std::max(static_cast<int>(monitor.top) + margin, bottomY - height + m.Px(kShadowDip));

    m.motion.Cancel(m.hwnd);
    SetWindowPos(m.hwnd, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE);
    m.Paint();
    m.motion.Prepare(*m.device, m.surface, 0.5f);
    SetWindowPos(m.hwnd, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    platform::BringToFront(m.hwnd);
    m.visible = m.surface.Valid();
    if (m.visible) m.motion.Open(m.hwnd, *m.device, m.surface);
}

void PopupMenu::Hide() { impl_->Hide(); }

bool PopupMenu::Visible() const { return impl_->visible; }

} // namespace bruma::shell

#include "shell/network_panel.h"

#include <algorithm>
#include <cwchar>

#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kClassName[] = L"BrumaNetwork";

// Panel geometry, in DIPs.
constexpr float kWidthDip = 300.0f;
constexpr float kHeaderDip = 40.0f;
constexpr float kRowDip = 34.0f;
constexpr float kRadius = 12.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kPadding = 10.0f;
constexpr float kRowInset = 12.0f;
constexpr float kOverflowDip = 24.0f;
constexpr int kMaxRows = 6;
constexpr float kStrokeWidth = 1.0f;
constexpr float kGapDip = th::BarMarginY;

// Signal indicator: four bars sharing one baseline, growing left to right.
constexpr float kBarWidth = 3.0f;
constexpr float kBarGap = 2.0f;
constexpr float kBarHeights[4] = {4.0f, 7.0f, 10.0f, 13.0f};
constexpr float kSignalWidth = 4.0f * kBarWidth + 3.0f * kBarGap;
constexpr float kSignalGap = 12.0f;

// Right-hand state cluster.
constexpr float kLockSize = 12.0f;
constexpr float kDotRadius = 3.0f;
constexpr float kDotGap = 8.0f;

bool Contains(const RECT& rect, const POINT& point) {
    return point.x >= rect.left && point.x < rect.right && point.y >= rect.top &&
           point.y < rect.bottom;
}

// 0..100 -> 1..4 bars at the 25/50/75/100 steps; even a 1% network reads as seen.
int FilledBars(int quality) { return std::clamp(1 + quality / 25, 1, 4); }

struct StateCluster {
    D2D1_RECT_F lock{};
    D2D1_POINT_2F dot{};
    bool hasLock = false;
    bool hasDot = false;
};

// Padlock first, then the accent dot on the trailing edge, both inset by kRowInset.
StateCluster ClusterAt(const D2D1_RECT_F& row, const platform::WifiNetwork& network) {
    StateCluster cluster;
    const float midY = (row.top + row.bottom) * 0.5f;
    float right = row.right - kRowInset;

    if (network.connected) {
        cluster.hasDot = true;
        cluster.dot = D2D1::Point2F(right - kDotRadius, midY);
        right -= kDotRadius * 2.0f;
    }
    if (network.secure) {
        if (cluster.hasDot) right -= kDotGap;
        cluster.hasLock = true;
        cluster.lock = D2D1::RectF(right - kLockSize, row.top, right, row.bottom);
    }
    return cluster;
}

// The label must stop before the cluster, whatever the cluster turns out to be.
float ClusterLeft(const D2D1_RECT_F& row, const StateCluster& cluster) {
    if (cluster.hasLock) return cluster.lock.left;
    if (cluster.hasDot) return cluster.dot.x - kDotRadius;
    return row.right - kRowInset;
}

} // namespace

bool NetworkPanel::Create(gfx::Device& device, HINSTANCE instance,
                          platform::Network& network) {
    device_ = &device;
    network_ = &network;

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }

    auto make = [&](const wchar_t* family, float size, DWRITE_TEXT_ALIGNMENT align,
                    ComPtr<IDWriteTextFormat>& out) {
        return SUCCEEDED(dwrite_->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                                   DWRITE_FONT_STYLE_NORMAL,
                                                   DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                                   out.GetAddressOf())) &&
               SUCCEEDED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) &&
               SUCCEEDED(out->SetTextAlignment(align));
    };

    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_LEADING, title_)) return false;
    if (!make(th::UiFont, 11.0f, DWRITE_TEXT_ALIGNMENT_TRAILING, count_)) return false;
    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_LEADING, row_)) return false;
    if (!make(th::UiFont, 11.0f, DWRITE_TEXT_ALIGNMENT_LEADING, note_)) return false;
    if (!make(th::IconFont, kLockSize, DWRITE_TEXT_ALIGNMENT_CENTER, icons_)) return false;

    // A long SSID trims with an ellipsis instead of wrapping into the row below.
    row_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(row_.Get(), ellipsis_.GetAddressOf()))) {
        row_->SetTrimming(&trimming, ellipsis_.Get());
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

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP,
        kClassName, L"BrumaNetwork", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd_ != nullptr;
}

float NetworkPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

void NetworkPanel::Reload() {
    networks_.clear();
    hoverRow_ = -1;
    if (network_) networks_ = network_->Networks();

    const int total = static_cast<int>(networks_.size());
    swprintf_s(countText_, total == 1 ? L"%d network" : L"%d networks", total);

    const int hidden = total - kMaxRows;
    if (hidden > 0) {
        swprintf_s(overflowText_, hidden == 1 ? L"%d more network" : L"%d more networks",
                   hidden);
    } else {
        overflowText_[0] = L'\0';
    }
}

float NetworkPanel::HeightDip() const {
    const int rows = std::min(static_cast<int>(networks_.size()), kMaxRows);
    float height = kHeaderDip + static_cast<float>(rows) * kRowDip + kPadding;
    if (static_cast<int>(networks_.size()) > kMaxRows) height += kOverflowDip;
    return height;
}

D2D1_RECT_F NetworkPanel::RowRectDip(int index, float widthDip) const {
    const float top = kHeaderDip + static_cast<float>(index) * kRowDip;
    return D2D1::RectF(kPadding, top, widthDip - kPadding, top + kRowDip);
}

int NetworkPanel::RowAt(float xDip, float yDip) const {
    const int rows = std::min(static_cast<int>(networks_.size()), kMaxRows);
    for (int i = 0; i < rows; ++i) {
        const D2D1_RECT_F row = RowRectDip(i, kWidthDip);
        if (xDip >= row.left && xDip <= row.right && yDip >= row.top && yDip <= row.bottom) {
            return i;
        }
    }
    return -1;
}

bool NetworkPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    iconPx_ = iconPx;
    barPx_ = barPx;
    Reload();

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };

    const int widthPx = px(kWidthDip);
    const int heightPx = px(HeightDip());
    int left = (iconPx.left + iconPx.right) / 2 - widthPx / 2;
    int top = barPx.bottom + px(kGapDip);

    // Keep the whole panel on the monitor that owns the bar.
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

    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    Paint();
    visible_ = surface_.Valid();
    return visible_;
}

void NetworkPanel::Hide() {
    if (!visible_) return;
    ShowWindow(hwnd_, SW_HIDE);
    visible_ = false;
    hoverRow_ = -1;
}

bool NetworkPanel::PointInside(const POINT& point) const {
    if (!hwnd_) return false;

    RECT panel{};
    GetWindowRect(hwnd_, &panel);
    if (Contains(panel, point) || Contains(iconPx_, point)) return true;

    // The pointer may cut the corner of the gap between the icon and the panel.
    const RECT bridge{panel.left, iconPx_.bottom, panel.right, panel.top};
    return Contains(bridge, point);
}

void NetworkPanel::Tick() {
    if (!visible_) return;

    POINT point{};
    if (GetCursorPos(&point) && !PointInside(point)) Hide();
}

void NetworkPanel::Paint() {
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
        ComPtr<ID2D1SolidColorBrush> background, border, hover, group, text, dim, accent;
        context->CreateSolidColorBrush(th::BarBg, background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());
        context->CreateSolidColorBrush(th::GroupBg, group.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());

        // Half the stroke would be clipped if the border sat on the surface edge.
        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT panel =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        const D2D1_RECT_F header = D2D1::RectF(kPadding + kRowInset, 0.0f,
                                               width - kPadding - kRowInset, kHeaderDip);
        ui::DrawGlyph(context, L"Wi-Fi", title_.Get(), text.Get(), header);
        ui::DrawGlyph(context, countText_, count_.Get(), dim.Get(), header);

        const int rows = std::min(static_cast<int>(networks_.size()), kMaxRows);
        for (int i = 0; i < rows; ++i) {
            const D2D1_RECT_F row = RowRectDip(i, width);
            if (i == hoverRow_) {
                ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
            }

            const platform::WifiNetwork& network = networks_[static_cast<size_t>(i)];
            const float midY = (row.top + row.bottom) * 0.5f;

            // Signal: the tallest bar is centred, the rest grow from its baseline.
            const float signalLeft = row.left + kRowInset;
            const float baseline = midY + kBarHeights[3] * 0.5f;
            const int filled = FilledBars(network.signalQuality);
            for (int bar = 0; bar < 4; ++bar) {
                const float left = signalLeft + static_cast<float>(bar) * (kBarWidth + kBarGap);
                const D2D1_RECT_F rect = D2D1::RectF(left, baseline - kBarHeights[bar],
                                                     left + kBarWidth, baseline);
                ui::FillPill(context, bar < filled ? text.Get() : group.Get(),
                             ui::RoundedRect(rect, kBarWidth * 0.5f));
            }

            const StateCluster cluster = ClusterAt(row, network);
            const float labelLeft = signalLeft + kSignalWidth + kSignalGap;
            const float labelRight = ClusterLeft(row, cluster) - kSignalGap;
            ui::DrawGlyph(context, network.ssid.c_str(), row_.Get(), text.Get(),
                          D2D1::RectF(labelLeft, row.top, labelRight, row.bottom));

            if (cluster.hasLock) {
                ui::DrawGlyph(context, th::glyph::Lock, icons_.Get(), dim.Get(), cluster.lock);
            }
            if (cluster.hasDot) {
                ui::DrawDot(context, accent.Get(), cluster.dot, kDotRadius);
            }
        }

        if (overflowText_[0]) {
            const float top = kHeaderDip + static_cast<float>(rows) * kRowDip;
            ui::DrawGlyph(context, overflowText_, note_.Get(), dim.Get(),
                          D2D1::RectF(kPadding + kRowInset, top, width - kPadding - kRowInset,
                                      top + kOverflowDip));
        }
    });
}

LRESULT CALLBACK NetworkPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<NetworkPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<NetworkPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT NetworkPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
    case WM_MOUSEMOVE: {
        if (!trackingMouse_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            trackingMouse_ = TrackMouseEvent(&track) != FALSE;
        }
        const float dpi = Dpi();
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;
        const int next = RowAt(xDip, yDip);
        if (next != hoverRow_) {
            hoverRow_ = next;
            Paint();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        if (hoverRow_ >= 0) {
            hoverRow_ = -1;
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

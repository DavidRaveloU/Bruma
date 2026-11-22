#include "shell/network_panel.h"

#include <algorithm>
#include <cwchar>
#include <string>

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
constexpr float kStrokeWidth = 1.0f;
constexpr float kGapDip = th::BarMarginY;

// Six rows when there is no status strip. The strip is 24 DIP tall and sits
// between the header and the list, so while it is shown the list loses one row
// and the height stays close to the idle one without ever overlapping.
constexpr int kRowsIdle = 6;
constexpr int kRowsWithStatus = 5;
constexpr float kStatusDip = 24.0f;
constexpr float kStatusTextSize = 11.0f;

// Scrollbar: a 3 DIP rounded thumb on the trailing edge, inside a wider grab
// band because 3 DIP is too thin to hit reliably.
constexpr float kScrollWidth = 3.0f;
constexpr float kScrollGrabWidth = 11.0f;
constexpr float kScrollMinThumb = 16.0f;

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

// Radio switch in the header: 36x20 track, 8 DIP knob inset 2 DIP, on the right.
// The hit target is taller than the track so it clears the 26 DIP minimum.
constexpr float kSwitchWidth = 36.0f;
constexpr float kSwitchHeight = 20.0f;
constexpr float kSwitchRadius = kSwitchHeight * 0.5f;
constexpr float kSwitchKnobRadius = 8.0f;
constexpr float kSwitchInset = 2.0f;
constexpr float kSwitchGap = 10.0f;
constexpr float kSwitchHitHeight = 26.0f;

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
StateCluster ClusterAt(const D2D1_RECT_F& row, const core::WifiNetwork& network) {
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
                          platform::Network& network, platform::Radio& radio) {
    device_ = &device;
    network_ = &network;
    radio_ = &radio;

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
    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_CENTER, message_)) return false;
    if (!make(th::UiFont, kStatusTextSize, DWRITE_TEXT_ALIGNMENT_LEADING, statusText_)) return false;
    if (!make(th::UiFont, 13.0f, DWRITE_TEXT_ALIGNMENT_LEADING, row_)) return false;
    if (!make(th::IconFont, kLockSize, DWRITE_TEXT_ALIGNMENT_CENTER, icons_)) return false;

    // A long SSID trims with an ellipsis instead of wrapping into the row below.
    row_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    statusText_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(row_.Get(), ellipsis_.GetAddressOf()))) {
        row_->SetTrimming(&trimming, ellipsis_.Get());
        statusText_->SetTrimming(&trimming, ellipsis_.Get());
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

void NetworkPanel::LoadNetworks() {
    networks_.clear();
    // A switched-off radio has no scan results; asking WLAN would only return
    // stale entries the panel is not allowed to show.
    if (network_ && !RadioOff()) networks_ = network_->Networks();

    const int total = static_cast<int>(networks_.size());
    swprintf_s(countText_, total == 1 ? L"%d network" : L"%d networks", total);
}

void NetworkPanel::Reload() {
    hoverRow_ = -1;
    scrollDip_ = 0.0f;
    LoadNetworks();
}

// Only a radio that exists and is off blocks the list: when WinRT could not
// reach the radio, WLAN may still enumerate networks and hiding them would be
// worse than a switch that does nothing.
bool NetworkPanel::RadioOff() const {
    return radio_ && radio_->Available() && !radio_->IsOn();
}

void NetworkPanel::Refresh() {
    if (!visible_) return;
    Reload();
    Paint();
}

void NetworkPanel::SyncStatus() {
    if (!network_) return;

    const core::ConnectionStatus& live = network_->Connection();
    if (live.phase == status_.phase && live.ssid == status_.ssid) return;

    status_ = live;
    // The scan result also carries the connected flag behind the accent dot, so
    // pick up the new link without throwing away the scroll position.
    LoadNetworks();
    if (hoverRow_ >= static_cast<int>(networks_.size())) hoverRow_ = -1;
    // The strip changes how many rows fit: re-clamp the scroll, and while the
    // panel is on screen resize it before the repaint so no row sits under it.
    scrollDip_ = std::clamp(scrollDip_, 0.0f, MaxScrollDip());
    if (!visible_ || !hwnd_) return;

    RECT client{};
    if (GetClientRect(hwnd_, &client)) {
        const int heightPx =
            MulDiv(static_cast<int>(HeightDip()), static_cast<int>(Dpi()), 96);
        if (client.bottom != heightPx) {
            SetWindowPos(hwnd_, nullptr, 0, 0, client.right, heightPx,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    Paint();
}

float NetworkPanel::WidthDip() const {
    RECT client{};
    if (!hwnd_ || !GetClientRect(hwnd_, &client)) return kWidthDip;
    return static_cast<float>(client.right) * 96.0f / Dpi();
}

// The scrolling viewport: below the header (and the status strip), above the
// bottom padding.
float NetworkPanel::StripHeightDip() const {
    return status_.phase == core::ConnectionPhase::Idle ? 0.0f : kStatusDip;
}

int NetworkPanel::VisibleRows() const {
    return StripHeightDip() > 0.0f ? kRowsWithStatus : kRowsIdle;
}

// Whole window: header, optional strip, visible rows and the bottom padding.
float NetworkPanel::HeightDip() const {
    return kHeaderDip + StripHeightDip() + static_cast<float>(VisibleRows()) * kRowDip +
           kPadding;
}

float NetworkPanel::VisibleHeightDip() const {
    return static_cast<float>(VisibleRows()) * kRowDip;
}

float NetworkPanel::MaxScrollDip() const {
    const float content = static_cast<float>(networks_.size()) * kRowDip;
    return std::max(0.0f, content - VisibleHeightDip());
}

D2D1_RECT_F NetworkPanel::ListRectDip(float widthDip) const {
    return D2D1::RectF(kPadding, kHeaderDip + StripHeightDip(), widthDip - kPadding,
                       kHeaderDip + StripHeightDip() + VisibleHeightDip());
}

D2D1_RECT_F NetworkPanel::RowRectDip(int index, float widthDip) const {
    const float top = kHeaderDip + StripHeightDip() + static_cast<float>(index) * kRowDip -
                      scrollDip_;
    return D2D1::RectF(kPadding, top, widthDip - kPadding, top + kRowDip);
}

// Right-aligned with the rows, vertically centred in the header.
D2D1_RECT_F NetworkPanel::SwitchRectDip(float widthDip) const {
    const float right = widthDip - kPadding - kRowInset;
    const float top = (kHeaderDip - kSwitchHeight) * 0.5f;
    return D2D1::RectF(right - kSwitchWidth, top, right, top + kSwitchHeight);
}

D2D1_RECT_F NetworkPanel::SwitchHitRectDip(float widthDip) const {
    const D2D1_RECT_F track = SwitchRectDip(widthDip);
    const float midY = (track.top + track.bottom) * 0.5f;
    const float half = kSwitchHitHeight * 0.5f;
    return D2D1::RectF(track.left, midY - half, track.right, midY + half);
}

D2D1_RECT_F NetworkPanel::ScrollTrackRectDip(float widthDip) const {
    const D2D1_RECT_F list = ListRectDip(widthDip);
    const float right = widthDip - kPadding;
    return D2D1::RectF(right - kScrollWidth, list.top, right, list.bottom);
}

D2D1_RECT_F NetworkPanel::ScrollHitRectDip(float widthDip) const {
    const D2D1_RECT_F track = ScrollTrackRectDip(widthDip);
    const float midX = (track.left + track.right) * 0.5f;
    const float half = kScrollGrabWidth * 0.5f;
    return D2D1::RectF(midX - half, track.top, midX + half, track.bottom);
}

// Proportional thumb, never shorter than kScrollMinThumb so it stays grabbable.
D2D1_RECT_F NetworkPanel::ThumbRectDip(float widthDip, float trackHeightDip) const {
    const D2D1_RECT_F track = ScrollTrackRectDip(widthDip);
    const float maxScroll = MaxScrollDip();
    if (maxScroll <= 0.0f || trackHeightDip <= 0.0f) return D2D1::RectF();

    const float thumbHeight = std::min(
        trackHeightDip, std::max(kScrollMinThumb, trackHeightDip * VisibleHeightDip() /
                                                       (VisibleHeightDip() + maxScroll)));
    const float travel = trackHeightDip - thumbHeight;
    const float top = track.top + (travel > 0.0f ? scrollDip_ / maxScroll * travel : 0.0f);
    return D2D1::RectF(track.left, top, track.right, top + thumbHeight);
}

void NetworkPanel::ScrollTo(float offsetDip) {
    scrollDip_ = std::clamp(offsetDip, 0.0f, MaxScrollDip());
}

// Maps the thumb's travel onto the scroll range, so the thumb tracks the pointer.
void NetworkPanel::ScrollThumbTo(float yDip) {
    const D2D1_RECT_F track = ScrollTrackRectDip(WidthDip());
    const float trackHeight = track.bottom - track.top;
    const D2D1_RECT_F thumb = ThumbRectDip(WidthDip(), trackHeight);
    const float thumbHeight = thumb.bottom - thumb.top;
    const float travel = trackHeight - thumbHeight;
    if (travel <= 0.0f) return;

    const float top =
        std::clamp(yDip - dragOffsetDip_, track.top, track.top + travel);
    ScrollTo((top - track.top) / travel * MaxScrollDip());
}

int NetworkPanel::RowAt(float xDip, float yDip) const {
    const D2D1_RECT_F list = ListRectDip(WidthDip());
    if (yDip < list.top || yDip >= list.bottom) return -1;

    // Scroll offset is part of the hit test: a row scrolled above the list top
    // or below its bottom can never be the hovered one.
    const float contentY = yDip - list.top + scrollDip_;
    const int index = static_cast<int>(contentY / kRowDip);
    if (index < 0 || index >= static_cast<int>(networks_.size())) return -1;

    const D2D1_RECT_F row = RowRectDip(index, WidthDip());
    if (xDip < row.left || xDip > row.right) return -1;
    return index;
}

bool NetworkPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    iconPx_ = iconPx;
    barPx_ = barPx;
    Reload();
    // The panel can open long after the last poll: start from the real phase so
    // the strip and the row count match on the first paint.
    if (network_) status_ = network_->Connection();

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
    if (draggingThumb_) {
        ReleaseCapture();
        draggingThumb_ = false;
    }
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

    // WLAN reports progress on its own thread; Poll() has already folded it into
    // the platform status by the time the bar's timer calls this.
    SyncStatus();

    // A drag can leave the panel without the pointer being gone on purpose.
    if (draggingThumb_) return;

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
        ComPtr<ID2D1SolidColorBrush> background, border, hover, group, text, dim, accent,
            danger;
        context->CreateSolidColorBrush(th::BarBg, background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());
        context->CreateSolidColorBrush(th::GroupBg, group.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::Danger, danger.GetAddressOf());

        // Half the stroke would be clipped if the border sat on the surface edge.
        const float half = kStrokeWidth * 0.5f;
        const D2D1_ROUNDED_RECT panel =
            ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
        ui::FillPill(context, background.Get(), panel);
        ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

        const D2D1_RECT_F header = D2D1::RectF(kPadding + kRowInset, 0.0f,
                                               width - kPadding - kRowInset, kHeaderDip);
        ui::DrawGlyph(context, L"Wi-Fi", title_.Get(), text.Get(), header);

        // The count stops before the switch instead of running under it.
        const D2D1_RECT_F track = SwitchRectDip(width);
        const bool radioOn = radio_ && radio_->IsOn();
        ui::DrawGlyph(context, countText_, count_.Get(), dim.Get(),
                      D2D1::RectF(header.left, header.top, track.left - kSwitchGap,
                                  header.bottom));

        ui::FillPill(context, radioOn ? accent.Get() : group.Get(),
                     ui::RoundedRect(track, kSwitchRadius));
        const float knobInset = kSwitchInset + kSwitchKnobRadius;
        const float knobX = radioOn ? track.right - knobInset : track.left + knobInset;
        ui::DrawDot(context, text.Get(), D2D1::Point2F(knobX, (track.top + track.bottom) * 0.5f),
                    kSwitchKnobRadius);

        // The status strip sits between the header and the list: one line, dim
        // while the attempt is alive and red once it failed. The layout already
        // reserved its height, so it can never cover a row.
        if (StripHeightDip() > 0.0f) {
            const core::ConnectionPhase phase = status_.phase;
            const bool failure = phase == core::ConnectionPhase::FailedAuth ||
                                 phase == core::ConnectionPhase::FailedNotFound ||
                                 phase == core::ConnectionPhase::FailedOther;
            std::wstring line = core::PhaseLabel(phase);
            if (failure && !status_.ssid.empty()) {
                line += L": ";
                line += status_.ssid;
            }
            ui::DrawGlyph(context, line.c_str(), statusText_.Get(),
                          failure ? danger.Get() : dim.Get(),
                          D2D1::RectF(kPadding + kRowInset, kHeaderDip,
                                      width - kPadding - kRowInset, kHeaderDip + kStatusDip));
        }

        // Rows scroll under the header and past the bottom padding, so the list
        // is clipped: a partly visible row is cut, never bled outside.
        const D2D1_RECT_F list = ListRectDip(width);
        const int count = static_cast<int>(networks_.size());
        context->PushAxisAlignedClip(list, D2D1_ANTIALIAS_MODE_ALIASED);
        if (RadioOff()) {
            ui::DrawGlyph(context, L"Wi-Fi is off", message_.Get(), dim.Get(), list);
        }
        for (int i = 0; i < count; ++i) {
            const core::WifiNetwork& network = networks_[static_cast<size_t>(i)];
            const D2D1_RECT_F row = RowRectDip(i, width);
            if (row.bottom <= list.top || row.top >= list.bottom) continue;

            // Only rows that do something yet get a hover: the connected row
            // disconnects, a row with a profile connects, the rest are inert
            // until the password flow exists.
            if (i == hoverRow_ && (network.connected || network.hasProfile)) {
                ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));
            }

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
        context->PopAxisAlignedClip();

        // No scrollbar when everything fits; otherwise it rides the list height.
        if (MaxScrollDip() > 0.0f) {
            const float listHeight = list.bottom - list.top;
            ui::FillPill(context, group.Get(),
                         ui::RoundedRect(ScrollTrackRectDip(width), kScrollWidth * 0.5f));
            ui::FillPill(context, dim.Get(),
                         ui::RoundedRect(ThumbRectDip(width, listHeight), kScrollWidth * 0.5f));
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

        if (draggingThumb_) {
            const float before = scrollDip_;
            ScrollThumbTo(yDip);
            if (scrollDip_ != before) {
                hoverRow_ = RowAt(xDip, yDip);
                Paint();
            }
            return 0;
        }

        const int next = RowAt(xDip, yDip);
        if (next != hoverRow_) {
            hoverRow_ = next;
            Paint();
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        const float dpi = Dpi();
        const float widthDip = WidthDip();
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;

        // The switch sits in the header, above the list, so it wins any overlap.
        const D2D1_RECT_F switchHit = SwitchHitRectDip(widthDip);
        if (xDip >= switchHit.left && xDip <= switchHit.right && yDip >= switchHit.top &&
            yDip <= switchHit.bottom) {
            if (radio_) radio_->SetOn(!radio_->IsOn());
            // Whatever Windows decided, the list follows the radio state.
            Reload();
            Paint();
            return 0;
        }

        const D2D1_RECT_F track = ScrollTrackRectDip(widthDip);
        const D2D1_RECT_F thumb = ThumbRectDip(widthDip, track.bottom - track.top);
        if (thumb.right > thumb.left) {
            // Grab the thumb anywhere in the wider band, not only its 3 DIP width.
            const D2D1_RECT_F hit = ScrollHitRectDip(widthDip);
            if (xDip >= hit.left && xDip <= hit.right && yDip >= thumb.top &&
                yDip <= thumb.bottom) {
                SetCapture(hwnd_);
                draggingThumb_ = true;
                dragOffsetDip_ = yDip - thumb.top;
                return 0;
            }
        }

        // Below the thumb: a row click. The connected row disconnects, a row
        // with a saved profile connects; anything else is still inert.
        const int row = RowAt(xDip, yDip);
        if (row < 0) break;

        const core::WifiNetwork& item = networks_[static_cast<size_t>(row)];
        if (item.connected) {
            if (network_) network_->DisconnectCurrent();
        } else if (item.hasProfile) {
            if (network_) network_->ConnectSaved(item.ssid);
        } else {
            break;
        }

        // Both platform calls set the phase synchronously so the strip moves on
        // the same click, without waiting for the next WLAN notification.
        SyncStatus();
        return 0;
    }
    case WM_LBUTTONUP:
        if (draggingThumb_) {
            draggingThumb_ = false;
            ReleaseCapture();
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
        // Capture taken away by another window: keep the scroll, drop the drag.
        draggingThumb_ = false;
        return 0;
    case WM_MOUSEWHEEL: {
        // One row per notch. Wheel messages may never reach a no-activate
        // window, which is why dragging the scrollbar exists.
        const float notches = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) /
                              static_cast<float>(WHEEL_DELTA);
        const float before = scrollDip_;
        ScrollTo(scrollDip_ - notches * kRowDip);
        if (scrollDip_ != before) Paint();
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

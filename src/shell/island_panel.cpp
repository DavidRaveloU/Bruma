#include "shell/island_panel.h"

#include <algorithm>

#include "platform/appearance.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kClassName[] = L"BrumaIsland";
constexpr UINT_PTR kMotionTimer = 1;
constexpr UINT_PTR kSlideTimer = 2;
constexpr UINT_PTR kFrameTimer = 3;
constexpr UINT kFrameMs = 16;
constexpr UINT kMotionSlackMs = 20;

constexpr float kRadius = 12.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kTabRadius = 14.0f;
// How much of the bottom edge of the frame rides the lower border while the height
// changes; more than the corner radius plus the stroke.
constexpr float kCapDip = 16.0f;
constexpr float kLiveDotRadius = 2.5f;
// The island grows from the middle of its top edge.
constexpr float kPivotX = 0.5f;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

} // namespace

bool IslandPanel::Create(gfx::Device& device, HINSTANCE instance) {
    device_ = &device;
    layout_ = ui::ComputeIslandLayout(1, 0.0f);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf()))) ||
        !MakeIslandFormat(dwrite_.Get(), th::IconFont, 15.0f, DWRITE_FONT_WEIGHT_NORMAL,
                          DWRITE_TEXT_ALIGNMENT_CENTER, tabIcons_) ||
        !MakeIslandFormat(dwrite_.Get(), L"Segoe UI Symbol", 15.0f, DWRITE_FONT_WEIGHT_NORMAL,
                          DWRITE_TEXT_ALIGNMENT_CENTER, tabSymbols_)) {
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
                            kClassName, L"BrumaIsland", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            instance, this);
    return hwnd_ != nullptr;
}

void IslandPanel::AddPage(IslandPage& page) {
    pages_.push_back(&page);
}

void IslandPanel::SetPages(std::vector<IslandPage*> pages) {
    pendingPages_ = std::move(pages);
    hasPendingPages_ = true;
}

float IslandPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

IslandPanel::Hit IslandPanel::HitTest(float xDip, float yDip) const {
    Hit hit;
    for (int i = 0; i < layout_.tabCount; ++i) {
        if (Inside(layout_.tab[i], xDip, yDip)) {
            hit.tab = i;
            return hit;
        }
    }
    if (yDip >= layout_.pageTop && !pages_.empty()) {
        hit.control = pages_[static_cast<size_t>(current_)]->HitAt(xDip, yDip - layout_.pageTop);
    }
    return hit;
}

unsigned IslandPanel::LiveMask() const {
    unsigned mask = 0;
    for (size_t i = 0; i < pages_.size() && i < ui::kMaxIslandTabs; ++i) {
        if (pages_[i]->Live()) mask |= 1u << i;
    }
    return mask;
}

unsigned IslandPanel::TabMask() const {
    unsigned mask = 0;
    for (size_t i = 0; i < pages_.size() && i < ui::kMaxIslandTabs; ++i) {
        if (pages_[i]->InTabs()) mask |= 1u << i;
    }
    return mask;
}

int IslandPanel::FirstTab() const {
    for (size_t i = 0; i < pages_.size(); ++i) {
        if (pages_[i]->InTabs()) return static_cast<int>(i);
    }
    return 0;
}

void IslandPanel::Relayout() {
    if (pages_.empty()) return;
    pageHeight_ = pages_[static_cast<size_t>(current_)]->HeightDip();
    tabMask_ = TabMask();
    layout_ = ui::ComputeIslandLayout(static_cast<int>(pages_.size()), pageHeight_, tabMask_);
    if (!visible_) return;
    // Same left edge and top, new height.
    RECT now{};
    GetWindowRect(hwnd_, &now);
    const int heightPx = MulDiv(static_cast<int>(layout_.heightDip), static_cast<int>(Dpi()), 96);
    SetWindowPos(hwnd_, nullptr, now.left, now.top, now.right - now.left, heightPx,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void IslandPanel::SwitchTo(int index) {
    if (index < 0 || index >= static_cast<int>(pages_.size()) || index == current_) return;
    EndSlide();
    RECT before{};
    GetWindowRect(hwnd_, &before);
    const int from = current_;
    current_ = index;
    pages_[static_cast<size_t>(current_)]->Opened();
    hoverControl_ = -1;
    Relayout();
    if (!SlidePages(from, index, before.bottom - before.top)) Paint();
}

void IslandPanel::React(PageReaction reaction) {
    switch (reaction) {
    case PageReaction::Close: Hide(); break;
    case PageReaction::Repaint:
        Relayout();
        Paint();
        break;
    case PageReaction::None: break;
    }
}

void IslandPanel::EndCapture() {
    captured_ = false;
    if (GetCapture() == hwnd_) ReleaseCapture();
    if (!pages_.empty()) {
        React(pages_[static_cast<size_t>(current_)]->Release());
        // The pointer may have ended up over something else than where it went down.
        Paint();
    }
}

void IslandPanel::AbortSlide() {
    KillTimer(hwnd_, kSlideTimer);
    sliding_ = false;
    if (device_) carousel_.End(*device_);
}

void IslandPanel::EndSlide() {
    if (!sliding_) return;
    KillTimer(hwnd_, kSlideTimer);
    sliding_ = false;
    // The window takes its final height and the surface the finished picture while the
    // layers still cover it, so removing them reveals the same thing.
    Relayout();
    Paint();
    carousel_.End(*device_);
}

bool IslandPanel::SlidePages(int from, int to, int fromHeightPx) {
    if (!visible_ || !surface_.Valid() || !platform::AnimationsEnabled()) return false;

    RECT client{};
    GetClientRect(hwnd_, &client);
    const int toHeightPx = client.bottom;
    const int tallPx = (std::max)(fromHeightPx, toHeightPx);
    const float dpi = Dpi();
    const auto px = [dpi](float dip) { return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96); };

    // The window is as tall as the taller page for the length of the motion.
    if (tallPx != toHeightPx) {
        RECT now{};
        GetWindowRect(hwnd_, &now);
        SetWindowPos(hwnd_, nullptr, now.left, now.top, now.right - now.left, tallPx,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }

    IslandPage& leaving = *pages_[static_cast<size_t>(from)];
    IslandPage& arriving = *pages_[static_cast<size_t>(to)];
    gfx::Carousel::Setup setup;
    setup.viewportPx = RECT{0, px(layout_.pageTop), client.right, tallPx};
    setup.pageLayerHeightPx = (std::max)(px(leaving.HeightDip()), px(arriving.HeightDip()));
    setup.frameHeightPx = tallPx;
    setup.capPx = px(kCapDip);
    setup.fromHeightPx = fromHeightPx;
    setup.dpi = dpi;
    if (!carousel_.Begin(*device_, surface_, setup)) return false;

    const unsigned live = LiveMask();
    const float tallDip = static_cast<float>(tallPx) * 96.0f / dpi;
    carousel_.DrawFrameBody(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        PaintFrame(context, width, height, nullptr, live);
    });
    // The cap holds the bottom edge of the same frame, cut from its lowest rows.
    carousel_.DrawFrameCap(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        IslandPalette palette;
        palette.Create(context);
        D2D1_MATRIX_3X2_F base;
        context->GetTransform(&base);
        context->SetTransform(D2D1::Matrix3x2F::Translation(0.0f, height - tallDip) * base);
        const float half = kStrokeWidth * 0.5f;
        const D2D1_RECT_F bounds = D2D1::RectF(half, half, width - half, tallDip - half);
        ui::FillPill(context, palette.background.Get(), ui::RoundedRect(bounds, kRadius));
        ui::StrokePill(context, palette.border.Get(), ui::RoundedRect(bounds, kRadius),
                       kStrokeWidth);
        context->SetTransform(base);
    });
    const auto paintPage = [](IslandPage& page) {
        return [&page](ID2D1DeviceContext* context, float, float) {
            IslandPalette palette;
            palette.Create(context);
            page.Paint(context, palette, -1);
        };
    };
    carousel_.DrawOutgoing(*device_, paintPage(leaving));
    carousel_.DrawIncoming(*device_, paintPage(arriving));

    // The surface of the window is blank for the length of the slide: the layers carry it.
    sliding_ = true;
    Paint();
    if (!carousel_.Run(*device_, to > from ? 1 : -1, th::motion::PageSlideMs, toHeightPx)) {
        EndSlide();
        return true;
    }
    SetTimer(hwnd_, kSlideTimer, static_cast<UINT>(th::motion::PageSlideMs) + kMotionSlackMs, nullptr);
    return true;
}

bool IslandPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (hasPendingPages_ && !visible_) {
        pages_ = std::move(pendingPages_);
        hasPendingPages_ = false;
    }
    if (!hwnd_ || !device_ || pages_.empty()) return false;

    // Open on the widget that needs the user (a timer ringing), else on the first that is
    // going on (music playing, a timer running), else the first that has something to show.
    current_ = FirstTab();
    for (size_t i = 0; i < pages_.size(); ++i) {
        if (pages_[i]->Urgent()) {
            current_ = static_cast<int>(i);
            break;
        }
    }
    if (!pages_[static_cast<size_t>(current_)]->Urgent()) {
        for (size_t i = 0; i < pages_.size(); ++i) {
            if (pages_[i]->InTabs() && pages_[i]->Live()) {
                current_ = static_cast<int>(i);
                break;
            }
        }
    }
    if (!pages_[static_cast<size_t>(current_)]->Urgent() && !pages_[static_cast<size_t>(current_)]->Live()) {
        for (size_t i = 0; i < pages_.size(); ++i) {
            if (pages_[i]->InTabs() && pages_[i]->Present()) {
                current_ = static_cast<int>(i);
                break;
            }
        }
    }
    pages_[static_cast<size_t>(current_)]->Opened();
    hoverTab_ = -1;
    hoverControl_ = -1;
    visible_ = false; // Relayout must not resize a window that is not up yet
    Relayout();

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    int left = (iconPx.left + iconPx.right - widthPx) / 2;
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

    // Sized and painted while still hidden, and set to the start of the motion
    // before it appears, so the first frame is never the finished panel.
    KillTimer(hwnd_, kMotionTimer);
    phase_ = Phase::Idle;
    AbortSlide();
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx, SWP_NOACTIVATE);
    Paint();
    const bool animate = platform::AnimationsEnabled();
    if (surface_.Valid()) {
        surface_.SetMotion(*device_, animate ? 0.0f : 1.0f,
                           animate ? th::motion::IslandScaleFrom : 1.0f, kPivotX);
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    platform::BringToFront(hwnd_);

    visible_ = surface_.Valid();
    if (visible_ && animate) BeginMotion(Phase::Opening);
    return visible_;
}

void IslandPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    hoverTab_ = -1;
    hoverControl_ = -1;
    if (captured_) EndCapture();
    if (frameTimer_) {
        KillTimer(hwnd_, kFrameTimer);
        frameTimer_ = false;
    }

    if (platform::AnimationsEnabled() && IsWindowVisible(hwnd_)) {
        BeginMotion(Phase::Closing);
        return;
    }
    KillTimer(hwnd_, kMotionTimer);
    phase_ = Phase::Idle;
    ShowWindow(hwnd_, SW_HIDE);
}

void IslandPanel::BeginMotion(Phase phase) {
    const bool opening = phase == Phase::Opening;
    const int durationMs = opening ? th::motion::IslandOpenMs : th::motion::IslandCloseMs;
    if (!surface_.Animate(*device_, opening, durationMs, th::motion::IslandScaleFrom, kPivotX)) {
        // Without motion a closing panel must still go away, and an opening one is
        // already at its resting state.
        phase_ = Phase::Idle;
        if (!opening) ShowWindow(hwnd_, SW_HIDE);
        return;
    }
    phase_ = phase;
    // The compositor runs the curve; this single shot only marks where it ends, so
    // a closed panel can be hidden.
    SetTimer(hwnd_, kMotionTimer, static_cast<UINT>(durationMs) + kMotionSlackMs, nullptr);
}

void IslandPanel::EndMotion() {
    KillTimer(hwnd_, kMotionTimer);
    const Phase finished = phase_;
    phase_ = Phase::Idle;
    if (finished == Phase::Closing) ShowWindow(hwnd_, SW_HIDE);
}

void IslandPanel::Tick() {
    if (!visible_ || pages_.empty() || sliding_) return;
    // The page on show lost its tab (the music stopped): move to the first one left.
    if (!pages_[static_cast<size_t>(current_)]->InTabs()) {
        SwitchTo(FirstTab());
        return;
    }
    IslandPage& page = *pages_[static_cast<size_t>(current_)];
    if (TabMask() != tabMask_) {
        Relayout();
        Paint();
        return;
    }
    // The page grew or shrank (a source came, an item was copied): resize, repaint.
    if (page.HeightDip() != pageHeight_) {
        Relayout();
        Paint();
        return;
    }
    if (page.Dirty() || LiveMask() != liveMask_) Paint();
}

void IslandPanel::PaintFrame(ID2D1DeviceContext* context, float width, float height,
                             IslandPage* page, unsigned live) {
    IslandPalette palette;
    palette.Create(context);

    // Half the stroke would be clipped if the border sat on the surface edge.
    const float half = kStrokeWidth * 0.5f;
    const D2D1_RECT_F bounds = D2D1::RectF(half, half, width - half, height - half);
    ui::FillPill(context, palette.background.Get(), ui::RoundedRect(bounds, kRadius));

    // The tabs: the current one lit, a dot on those with something going on.
    for (int i = 0; i < layout_.tabCount; ++i) {
        const D2D1_RECT_F rect = layout_.tab[i];
        const bool selected = i == current_;
        if (selected) {
            ui::FillPill(context, palette.accentSoft.Get(), ui::RoundedRect(rect, kTabRadius));
        } else if (i == hoverTab_) {
            ui::FillPill(context, palette.hoverBg.Get(), ui::RoundedRect(rect, kTabRadius));
        }
        const IslandPage& tabPage = *pages_[static_cast<size_t>(i)];
        ui::DrawGlyph(context, tabPage.Glyph(),
                      tabPage.GlyphIsSymbol() ? tabSymbols_.Get() : tabIcons_.Get(),
                      selected ? palette.text.Get() : palette.dim.Get(), rect);
        if (live & (1u << i)) {
            ui::DrawDot(context, palette.accent.Get(),
                        D2D1::Point2F(rect.right - 7.0f, rect.top + 6.0f), kLiveDotRadius);
        }
    }

    // The page paints in its own coordinates, below the tabs.
    D2D1_MATRIX_3X2_F base;
    context->GetTransform(&base);
    if (page) {
        context->SetTransform(D2D1::Matrix3x2F::Translation(0.0f, layout_.pageTop) * base);
        page->Paint(context, palette, hoverControl_);
        context->SetTransform(base);
    }

    ui::StrokePill(context, palette.border.Get(), ui::RoundedRect(bounds, kRadius),
                   kStrokeWidth);
}

void IslandPanel::Paint() {
    if (!device_ || !hwnd_ || pages_.empty()) return;

    RECT client{};
    GetClientRect(hwnd_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, client.right, client.bottom, Dpi())) return;
    } else if (!surface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    IslandPage& page = *pages_[static_cast<size_t>(current_)];
    const unsigned live = LiveMask();

    surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        if (!sliding_) PaintFrame(context, width, height, &page, live);
    });

    liveMask_ = live;

    // A page that animates itself is repainted every frame until it settles.
    const bool animating = !sliding_ && page.Animating();
    if (animating && !frameTimer_) {
        frameTimer_ = SetTimer(hwnd_, kFrameTimer, kFrameMs, nullptr) != 0;
    } else if (!animating && frameTimer_) {
        KillTimer(hwnd_, kFrameTimer);
        frameTimer_ = false;
    }
}

LRESULT CALLBACK IslandPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<IslandPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<IslandPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT IslandPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
    const float scale = 96.0f / Dpi();
    const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * scale;
    const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * scale;

    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd_, &paint);
        EndPaint(hwnd_, &paint);
        return 0;
    }
    case WM_TIMER:
        if (wParam == kMotionTimer) EndMotion();
        if (wParam == kSlideTimer) EndSlide();
        if (wParam == kFrameTimer) Paint();
        return 0;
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
    case WM_CHAR: {
        if (pages_.empty()) return 0;
        const wchar_t ch = static_cast<wchar_t>(wParam);
        // Escape closes (WM_KEYDOWN); the other control characters mean nothing.
        if (ch < 32 && ch != 8 && ch != 9 && ch != 13) return 0;
        switch (pages_[static_cast<size_t>(current_)]->Typed(ch)) {
        case PageReaction::Close: Hide(); break;
        case PageReaction::Repaint:
            Relayout();
            Paint();
            break;
        case PageReaction::None: break;
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (pages_.empty()) return 0;
        const Hit hit = HitTest(xDip, yDip);
        if (hit.tab >= 0) {
            SwitchTo(hit.tab);
        } else if (hit.control >= 0) {
            // The pointer stays with the page until the button is up, so a drag that
            // leaves the window still ends.
            SetCapture(hwnd_);
            captured_ = true;
            React(pages_[static_cast<size_t>(current_)]->Press(hit.control, xDip,
                                                               yDip - layout_.pageTop));
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (captured_) EndCapture();
        return 0;
    case WM_CAPTURECHANGED:
        if (captured_) EndCapture();
        return 0;
    case WM_MOUSEMOVE: {
        if (captured_ && !pages_.empty()) {
            React(pages_[static_cast<size_t>(current_)]->Drag(xDip, yDip - layout_.pageTop));
            return 0;
        }
        if (!trackingLeave_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            trackingLeave_ = TrackMouseEvent(&track) != FALSE;
        }
        const Hit hit = HitTest(xDip, yDip);
        if (hit.tab != hoverTab_ || hit.control != hoverControl_) {
            hoverTab_ = hit.tab;
            hoverControl_ = hit.control;
            Paint();
        }
        break;
    }
    case WM_MOUSELEAVE:
        trackingLeave_ = false;
        if (hoverTab_ != -1 || hoverControl_ != -1) {
            hoverTab_ = -1;
            hoverControl_ = -1;
            Paint();
        }
        return 0;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd_, nullptr, target->left, target->top, target->right - target->left,
                     target->bottom - target->top, SWP_NOZORDER | SWP_NOACTIVATE);
        AbortSlide();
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

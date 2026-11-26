#include "shell/media_panel.h"

#include <algorithm>

#include "platform/appearance.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kClassName[] = L"BrumaMedia";
constexpr UINT_PTR kMotionTimer = 1;
constexpr UINT kMotionSlackMs = 20;

constexpr float kRadius = 12.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kCoverRadius = 10.0f;
constexpr float kTrackRadius = 2.0f;
constexpr float kChipRadius = 14.0f;
constexpr float kChipTextInset = 12.0f;
constexpr float kPlayingDotRadius = 3.0f;
// The island grows from the middle of its top edge.
constexpr float kPivotX = 0.5f;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

D2D1_POINT_2F Centre(const D2D1_RECT_F& rect) {
    return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
}

} // namespace

bool MediaPanel::Create(gfx::Device& device, HINSTANCE instance, platform::Media& media) {
    device_ = &device;
    media_ = &media;
    layout_ = ui::ComputeMediaPanelLayout(1);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    const auto make = [&](const wchar_t* family, float size, DWRITE_FONT_WEIGHT weight,
                          DWRITE_TEXT_ALIGNMENT align, ComPtr<IDWriteTextFormat>& out) {
        if (FAILED(dwrite_->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                             out.GetAddressOf())) ||
            FAILED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) ||
            FAILED(out->SetTextAlignment(align)) ||
            FAILED(out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP))) {
            return false;
        }
        // A long title ends in an ellipsis instead of spilling out of the panel.
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(out.Get(), ellipsis.GetAddressOf()))) {
            out->SetTrimming(&trimming, ellipsis.Get());
        }
        return true;
    };
    if (!make(th::UiFont, 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, title_) ||
        !make(th::UiFont, th::TextSize, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER,
              artist_) ||
        !make(th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, chip_) ||
        !make(th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, elapsed_) ||
        !make(th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_TRAILING, total_) ||
        !make(th::IconFont, 16.0f, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, icons_)) {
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
                            kClassName, L"BrumaMedia", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            instance, this);
    return hwnd_ != nullptr;
}

float MediaPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

ID2D1Bitmap* MediaPanel::CoverBitmap(ID2D1DeviceContext* context) {
    const std::vector<std::uint8_t>& pixels = media_->Art();
    const int px = media_->ArtPx();
    if (pixels.empty() || px <= 0) {
        cover_.Reset();
        coverFrom_ = nullptr;
        return nullptr;
    }
    // New pixels mean a new track.
    if (!cover_ || coverFrom_ != pixels.data()) {
        cover_.Reset();
        context->CreateBitmap(
            D2D1::SizeU(px, px), pixels.data(), px * 4,
            D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            cover_.GetAddressOf());
        coverFrom_ = pixels.data();
    }
    return cover_.Get();
}

int MediaPanel::ControlAt(float xDip, float yDip) const {
    if (Inside(layout_.playPause, xDip, yDip)) return 1;
    if (Inside(layout_.previous, xDip, yDip)) return 0;
    if (Inside(layout_.next, xDip, yDip)) return 2;
    for (int i = 0; i < layout_.chipCount; ++i) {
        if (Inside(layout_.chip[i], xDip, yDip)) return kChipBase + i;
    }
    return -1;
}

void MediaPanel::Relayout(int sources) {
    sources_ = sources;
    layout_ = ui::ComputeMediaPanelLayout(sources);
    if (!visible_) return;
    // Same left edge and top, new height.
    RECT now{};
    GetWindowRect(hwnd_, &now);
    const int heightPx = MulDiv(static_cast<int>(layout_.heightDip), static_cast<int>(Dpi()), 96);
    SetWindowPos(hwnd_, nullptr, now.left, now.top, now.right - now.left, heightPx,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

bool MediaPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_ || !media_) return false;
    if (!media_->State().active) return false;

    sources_ = media_->State().sources;
    layout_ = ui::ComputeMediaPanelLayout(sources_);
    hover_ = -1;
    cover_.Reset();
    coverFrom_ = nullptr;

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
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx, SWP_NOACTIVATE);
    Paint();
    const bool animate = platform::AnimationsEnabled();
    if (surface_.Valid()) {
        surface_.SetMotion(*device_, animate ? 0.0f : 1.0f, animate ? th::motion::IslandScaleFrom : 1.0f,
                           kPivotX);
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    platform::BringToFront(hwnd_);

    visible_ = surface_.Valid();
    if (visible_ && animate) BeginMotion(Phase::Opening);
    return visible_;
}

void MediaPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    hover_ = -1;

    if (platform::AnimationsEnabled() && IsWindowVisible(hwnd_)) {
        BeginMotion(Phase::Closing);
        return;
    }
    KillTimer(hwnd_, kMotionTimer);
    phase_ = Phase::Idle;
    ShowWindow(hwnd_, SW_HIDE);
}

void MediaPanel::BeginMotion(Phase phase) {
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

void MediaPanel::EndMotion() {
    KillTimer(hwnd_, kMotionTimer);
    const Phase finished = phase_;
    phase_ = Phase::Idle;
    if (finished == Phase::Closing) ShowWindow(hwnd_, SW_HIDE);
}

void MediaPanel::Tick() {
    if (!visible_) return;
    const core::MediaState state = media_->State();
    // Whatever was playing is gone: there is nothing left to show.
    if (!state.active) {
        Hide();
        return;
    }
    // A source came or went: the footer appears or disappears and the panel resizes.
    if (state.sources != sources_) {
        Relayout(state.sources);
        Paint();
        return;
    }
    const long long second = media_->Timeline().positionMs / 1000;
    if (!(state == painted_) || second != paintedSecond_ || media_->Art().data() != paintedCover_) {
        Paint();
    }
}

void MediaPanel::Paint() {
    if (!device_ || !hwnd_) return;

    RECT client{};
    GetClientRect(hwnd_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, client.right, client.bottom, Dpi())) return;
    } else if (!surface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    const core::MediaState state = media_->State();
    const core::MediaTimeline timeline = media_->Timeline();
    const std::vector<core::MediaSource> sources = media_->Sources();

    surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> background, border, track, accent, accentSoft, dim, text,
            hoverBg, shine;
        context->CreateSolidColorBrush(th::BarBg, background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, track.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::AccentSoft, accentSoft.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hoverBg.GetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f), shine.GetAddressOf());

        // Half the stroke would be clipped if the border sat on the surface edge.
        const float half = kStrokeWidth * 0.5f;
        const D2D1_RECT_F bounds = D2D1::RectF(half, half, width - half, height - half);
        ui::FillPill(context, background.Get(), ui::RoundedRect(bounds, kRadius));

        // The cover: the track's picture, or a plain soft tile without one.
        const D2D1_ROUNDED_RECT coverShape = ui::RoundedRect(layout_.cover, kCoverRadius);
        ID2D1Bitmap* cover = CoverBitmap(context);
        ComPtr<ID2D1BitmapBrush> coverBrush;
        if (cover && SUCCEEDED(context->CreateBitmapBrush(cover, coverBrush.GetAddressOf()))) {
            const float scale = (layout_.cover.right - layout_.cover.left) /
                                static_cast<float>(media_->ArtPx());
            coverBrush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            coverBrush->SetTransform(
                D2D1::Matrix3x2F::Scale(scale, scale) *
                D2D1::Matrix3x2F::Translation(layout_.cover.left, layout_.cover.top));
            context->FillRoundedRectangle(coverShape, coverBrush.Get());
        } else {
            context->FillRoundedRectangle(coverShape, accentSoft.Get());
        }

        const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format,
                                  const D2D1_RECT_F& rect, ID2D1Brush* brush) {
            context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect, brush,
                              D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };
        drawText(state.title, title_.Get(), layout_.title, text.Get());
        drawText(state.artist, artist_.Get(), layout_.artist, dim.Get());

        // Progress: the track, what has played, and the times at its ends. A stream
        // with no length shows an empty track and no times.
        ui::FillPill(context, track.Get(), ui::RoundedRect(layout_.track, kTrackRadius));
        const float progress = core::MediaProgress(timeline);
        if (progress > 0.0f) {
            D2D1_RECT_F played = layout_.track;
            played.right = played.left + (played.right - played.left) * progress;
            ui::FillPill(context, accent.Get(), ui::RoundedRect(played, kTrackRadius));
        }
        if (timeline.durationMs > 0) {
            drawText(core::FormatClock(timeline.positionMs), elapsed_.Get(), layout_.elapsed, dim.Get());
            drawText(core::FormatClock(timeline.durationMs), total_.Get(), layout_.total, dim.Get());
        }

        // Transport. The side buttons are plain glyphs that light up under the
        // pointer; play/pause is the accent disc.
        const auto sideButton = [&](const D2D1_RECT_F& rect, const wchar_t* glyph, bool hot) {
            if (hot) {
                ui::DrawDot(context, hoverBg.Get(), Centre(rect), (rect.right - rect.left) * 0.5f);
            }
            ui::DrawGlyph(context, glyph, icons_.Get(), hot ? text.Get() : dim.Get(), rect);
        };
        sideButton(layout_.previous, th::glyph::Previous, hover_ == 0);
        sideButton(layout_.next, th::glyph::Next, hover_ == 2);

        const float mainRadius = (layout_.playPause.right - layout_.playPause.left) * 0.5f;
        ui::DrawDot(context, accent.Get(), Centre(layout_.playPause), mainRadius);
        if (hover_ == 1) ui::DrawDot(context, shine.Get(), Centre(layout_.playPause), mainRadius);
        ui::DrawGlyph(context, state.playing ? th::glyph::Pause : th::glyph::Play, icons_.Get(),
                      background.Get(), layout_.playPause);

        // The source picker: one chip per app, the followed one lit, a dot on those
        // that are playing.
        for (int i = 0; i < layout_.chipCount && i < static_cast<int>(sources.size()); ++i) {
            const D2D1_RECT_F rect = layout_.chip[i];
            const core::MediaSource& source = sources[static_cast<size_t>(i)];
            const bool selected = i == state.selected;
            ID2D1Brush* fill = selected ? accentSoft.Get()
                                        : (hover_ == kChipBase + i ? hoverBg.Get() : track.Get());
            ui::FillPill(context, fill, ui::RoundedRect(rect, kChipRadius));
            D2D1_RECT_F label = rect;
            label.left += kChipTextInset;
            label.right -= kChipTextInset;
            if (source.playing) {
                ui::DrawDot(context, accent.Get(),
                            D2D1::Point2F(rect.left + kChipTextInset, (rect.top + rect.bottom) * 0.5f),
                            kPlayingDotRadius);
                label.left += kPlayingDotRadius * 2.0f + 4.0f;
            }
            drawText(source.name, chip_.Get(), label, selected ? text.Get() : dim.Get());
        }

        ui::StrokePill(context, border.Get(), ui::RoundedRect(bounds, kRadius), kStrokeWidth);
    });

    painted_ = state;
    paintedSecond_ = timeline.positionMs / 1000;
    paintedCover_ = media_->Art().data();
}

LRESULT CALLBACK MediaPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<MediaPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<MediaPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT MediaPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
    case WM_LBUTTONDOWN: {
        // The panel stays open: the controls change what is playing, and the
        // repaint comes with the next poll of the session.
        switch (ControlAt(xDip, yDip)) {
        case 0: media_->Previous(); break;
        case 1: media_->PlayPause(); break;
        case 2: media_->Next(); break;
        default: {
            const int control = ControlAt(xDip, yDip);
            if (control >= kChipBase) media_->Select(control - kChipBase);
            break;
        }
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!trackingLeave_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            trackingLeave_ = TrackMouseEvent(&track) != FALSE;
        }
        const int over = ControlAt(xDip, yDip);
        if (over != hover_) {
            hover_ = over;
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

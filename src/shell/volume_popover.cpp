#include "shell/volume_popover.h"

#include <algorithm>
#include <cmath>

#include "core/log.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kClassName[] = L"BrumaVolume";

// Panel geometry, in DIPs.
constexpr float kWidthDip = 180.0f;
constexpr float kHeightDip = 44.0f;
constexpr float kRadius = 10.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kTrackInsetX = th::PadX;
constexpr float kMuteDip = 26.0f;
constexpr float kMuteGap = 4.0f;
constexpr float kTrackLeftDip = kTrackInsetX + kMuteDip + kMuteGap;
constexpr float kTrackHeightDip = 6.0f;
constexpr float kTrackRadius = 4.0f;
constexpr float kKnobRadius = 5.0f;
constexpr float kTrackHitHeightDip = 24.0f;
constexpr float kGapDip = th::BarMarginY;

constexpr float kWheelStep = 0.02f;
constexpr float kLevelEpsilon = 1e-4f;

D2D1_RECT_F TrackRect(float widthDip, float heightDip) {
    const float midY = heightDip * 0.5f;
    return D2D1::RectF(kTrackLeftDip, midY - kTrackHeightDip * 0.5f, widthDip - kTrackInsetX,
                       midY + kTrackHeightDip * 0.5f);
}

// The track itself is 6 DIP tall; the click target is taller so it can be grabbed.
D2D1_RECT_F TrackHitRect(float widthDip, float heightDip) {
    const D2D1_RECT_F track = TrackRect(widthDip, heightDip);
    const float midY = (track.top + track.bottom) * 0.5f;
    return D2D1::RectF(track.left, midY - kTrackHitHeightDip * 0.5f, track.right,
                       midY + kTrackHitHeightDip * 0.5f);
}

// 26 DIP square, immediately left of the track and vertically centred.
D2D1_RECT_F MuteRect(float heightDip) {
    const float top = (heightDip - kMuteDip) * 0.5f;
    return D2D1::RectF(kTrackInsetX, top, kTrackInsetX + kMuteDip, top + kMuteDip);
}

} // namespace

bool VolumePopover::Create(gfx::Device& device, HINSTANCE instance, platform::Audio& audio) {
    device_ = &device;
    audio_ = &audio;

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    if (FAILED(dwrite_->CreateTextFormat(th::IconFont, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         th::IconSize, L"en-us", icons_.GetAddressOf())) ||
        FAILED(icons_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) ||
        FAILED(icons_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER))) {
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
    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, kClassName,
        L"BrumaVolume", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd_ != nullptr;
}

float VolumePopover::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

float VolumePopover::VisibleLevel() const {
    // Muting must read as silence: the stored level stays hidden while muted.
    if (!audio_ || audio_->Muted()) return 0.0f;
    return audio_->Level();
}

bool VolumePopover::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };

    const int widthPx = px(kWidthDip);
    const int heightPx = px(kHeightDip);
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
    // Taking the foreground is what makes the panel close on a click outside and
    // what routes Escape to it. The call goes through AttachThreadInput because a
    // process that is not the foreground owner is refused (see platform/focus.h).
    platform::BringToFront(hwnd_);
    Paint();
    visible_ = surface_.Valid();
    return visible_;
}

void VolumePopover::Hide() {
    if (!visible_) return;
    if (dragging_) {
        ReleaseCapture();
        dragging_ = false;
    }
    ShowWindow(hwnd_, SW_HIDE);
    visible_ = false;
}

void VolumePopover::Tick() {
    if (!visible_) return;

    if (audio_ && audio_->Level() > platform::Audio::kSilentLevel) {
        lastAudible_ = audio_->Level();
    }
    if (audio_ && std::fabs(VisibleLevel() - paintLevel_) > kLevelEpsilon) Paint();
}

void VolumePopover::ToggleMute() {
    if (!audio_) return;

    bool repaint = false;
    if (audio_->Muted()) {
        // Unmuting restores what was audible before the mute.
        audio_->SetMuted(false);
        if (audio_->Level() <= platform::Audio::kSilentLevel) {
            audio_->SetLevel(lastAudible_ > platform::Audio::kSilentLevel ? lastAudible_ : 1.0f);
        }
        repaint = true;
    } else if (audio_->Level() <= platform::Audio::kSilentLevel) {
        // Silence reached by lowering the slider or the hardware keys. The button
        // is an explicit request for sound and the level cannot say what to
        // restore, so give full volume instead of restoring zero.
        repaint = audio_->SetLevel(1.0f);
    } else {
        repaint = audio_->SetMuted(true);
    }

    if (repaint) Paint();
}

void VolumePopover::SetLevelAt(float xDip, float widthDip) {
    if (!audio_) return;

    const D2D1_RECT_F track = TrackRect(widthDip, kHeightDip);
    const float span = track.right - track.left;
    if (span <= 0.0f) return;

    // Picking a level is an explicit request for sound, so a muted endpoint unmutes
    // even when the picked level matches the stored one.
    bool repaint = false;
    if (audio_->Muted()) {
        // Picking a level is an explicit request for sound; the level itself is
        // applied from the pointer below, so no restore belongs here.
        audio_->SetMuted(false);
        repaint = true;
    }

    const float level = std::clamp((xDip - track.left) / span, 0.0f, 1.0f);
    if (std::fabs(level - audio_->Level()) > kLevelEpsilon) {
        if (audio_->SetLevel(level)) repaint = true;
    }
    if (repaint) Paint();
}

void VolumePopover::Paint() {
    if (!device_ || !hwnd_) return;

    RECT client{};
    GetClientRect(hwnd_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, client.right, client.bottom, Dpi())) return;
    } else if (!surface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    const float level = VisibleLevel();
    const bool muted = audio_ && audio_->Silent();

    const bool drawn =
        surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
            ComPtr<ID2D1SolidColorBrush> background, border, group, accent, dim, knob;
            context->CreateSolidColorBrush(th::BarBg, background.GetAddressOf());
            context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
            context->CreateSolidColorBrush(th::GroupBg, group.GetAddressOf());
            context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
            context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
            context->CreateSolidColorBrush(th::Text, knob.GetAddressOf());

            // Half the stroke would be clipped if the border sat on the surface edge.
            const float half = kStrokeWidth * 0.5f;
            const D2D1_ROUNDED_RECT panel = ui::RoundedRect(
                D2D1::RectF(half, half, width - half, height - half), kRadius);
            ui::FillPill(context, background.Get(), panel);
            ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

            // The mute button reads as muted by both glyph and colour.
            ui::DrawGlyph(context, muted ? th::glyph::Mute : th::glyph::Volume, icons_.Get(),
                          muted ? accent.Get() : dim.Get(), MuteRect(height));

            const D2D1_RECT_F track = TrackRect(width, height);
            ui::FillPill(context, group.Get(), ui::RoundedRect(track, kTrackRadius));

            const float knobX = track.left + level * (track.right - track.left);
            if (knobX > track.left) {
                ui::FillPill(context, accent.Get(),
                             ui::RoundedRect(
                                 D2D1::RectF(track.left, track.top, knobX, track.bottom),
                                 kTrackRadius));
            }
            ui::DrawDot(context, knob.Get(),
                        D2D1::Point2F(knobX, (track.top + track.bottom) * 0.5f), kKnobRadius);
        });

    if (drawn) paintLevel_ = level;
}

LRESULT CALLBACK VolumePopover::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<VolumePopover*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<VolumePopover*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT VolumePopover::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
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
        const float dpi = Dpi();
        RECT client{};
        GetClientRect(hwnd_, &client);
        const float widthDip = static_cast<float>(client.right) * 96.0f / dpi;
        const float heightDip = static_cast<float>(client.bottom) * 96.0f / dpi;
        const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
        const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / dpi;

        const D2D1_RECT_F mute = MuteRect(heightDip);
        if (xDip >= mute.left && xDip <= mute.right && yDip >= mute.top && yDip <= mute.bottom) {
            ToggleMute();
            return 0;
        }

        const D2D1_RECT_F hit = TrackHitRect(widthDip, heightDip);
        if (xDip < hit.left || xDip > hit.right || yDip < hit.top || yDip > hit.bottom) break;

        SetCapture(hwnd_);
        dragging_ = true;
        SetLevelAt(xDip, widthDip);
        return 0;
    }
    case WM_MOUSEMOVE:
        if (dragging_) {
            RECT client{};
            GetClientRect(hwnd_, &client);
            const float dpi = Dpi();
            const float widthDip = static_cast<float>(client.right) * 96.0f / dpi;
            const float xDip =
                static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / dpi;
            SetLevelAt(xDip, widthDip);
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (dragging_) {
            dragging_ = false;
            ReleaseCapture();
            return 0;
        }
        break;
    case WM_MOUSEWHEEL:
        // The panel is foreground, so the wheel reaches it without the shell's
        // scroll-inactive-windows routing.
        if (audio_) {
            const float notches = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) /
                                  static_cast<float>(WHEEL_DELTA);
            // Wheeling asks for sound as well, so it unmutes like the track does.
            bool repaint = false;
            if (audio_->Muted()) {
            // Unmuting restores what the user was listening to before muting.
            audio_->SetMuted(false);
            if (audio_->Level() <= platform::Audio::kSilentLevel) {
                audio_->SetLevel(lastAudible_ > platform::Audio::kSilentLevel ? lastAudible_ : 1.0f);
            }
            repaint = true;
        } else if (audio_->Level() <= platform::Audio::kSilentLevel) {
            // Silence without mute: the button is an explicit request for sound,
            // and the level alone cannot say which level to restore, so give full.
            repaint = audio_->SetLevel(1.0f);
        } else {
            repaint = audio_->SetMuted(true);
        }
            if (audio_->SetLevel(audio_->Level() + notches * kWheelStep)) repaint = true;
            if (repaint) Paint();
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

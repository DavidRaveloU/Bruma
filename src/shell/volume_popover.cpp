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

constexpr float kRadius = 10.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kTrackRadius = 4.0f;
constexpr float kKnobRadius = 5.0f;
constexpr float kRowRadius = 8.0f;
constexpr float kRowTextInset = 10.0f;
constexpr float kDotRadius = 3.0f;
constexpr float kDotColumn = 22.0f; // room kept free of text for the dot
constexpr float kGapDip = th::BarMarginY;

constexpr float kWheelStep = 0.02f;
constexpr float kLevelEpsilon = 1e-4f;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom;
}

} // namespace

bool VolumePopover::Create(gfx::Device& device, HINSTANCE instance, platform::Audio& audio) {
    device_ = &device;
    audio_ = &audio;
    layout_ = ui::ComputeVolumePanelLayout(0);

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

    // Device names run long ("Speakers (Realtek(R) Audio)"): one line, cut with "...".
    if (FAILED(dwrite_->CreateTextFormat(th::UiFont, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         th::TextSize, L"en-us", label_.GetAddressOf())) ||
        FAILED(label_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) ||
        FAILED(label_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP))) {
        return false;
    }
    ComPtr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(label_.Get(), ellipsis.GetAddressOf()))) {
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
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

void VolumePopover::ReadOutputs() {
    outputs_ = audio_ ? audio_->Outputs() : std::vector<core::AudioOutput>{};
    layout_ = ui::ComputeVolumePanelLayout(static_cast<int>(outputs_.size()));
    seenOutputRevision_ = audio_ ? audio_->OutputRevision() : 0;
    hover_ = -1;
}

bool VolumePopover::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_) return false;

    // Which outputs exist can change between openings (a headset plugged in), so
    // the list is read each time and the panel sized to it.
    ReadOutputs();

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };

    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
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

    motion_.Cancel(hwnd_);
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx, SWP_NOACTIVATE);
    Paint();
    motion_.Prepare(*device_, surface_, PanelMotion::PivotFor(iconPx, left, widthPx));
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // Taking the foreground is what makes the panel close on a click outside and
    // what routes Escape to it. The call goes through AttachThreadInput because a
    // process that is not the foreground owner is refused (see platform/focus.h).
    platform::BringToFront(hwnd_);
    visible_ = surface_.Valid();
    if (visible_) motion_.Open(hwnd_, *device_, surface_);
    return visible_;
}

void VolumePopover::Hide() {
    if (!visible_) return;
    if (dragging_) {
        ReleaseCapture();
        dragging_ = false;
    }
    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
}

void VolumePopover::Tick() {
    if (!visible_) return;

    if (audio_ && audio_->Level() > platform::Audio::kSilentLevel) {
        lastAudible_ = audio_->Level();
    }

    // The default output changed under the open panel: re-read the list. A device
    // added or removed while it is open is only noticed at the next opening.
    if (audio_ && audio_->OutputRevision() != seenOutputRevision_) {
        ReadOutputs();
        const float scale = Dpi() / 96.0f;
        SetWindowPos(hwnd_, nullptr, 0, 0, static_cast<int>(layout_.widthDip * scale),
                     static_cast<int>(layout_.heightDip * scale),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        Paint();
        return;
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

void VolumePopover::SetLevelAt(float xDip) {
    if (!audio_) return;

    const float span = layout_.track.right - layout_.track.left;
    if (span <= 0.0f) return;

    // Picking a level is an explicit request for sound, so a muted endpoint unmutes
    // even when the picked level matches the stored one.
    bool repaint = false;
    if (audio_->Muted()) {
        // The level itself is applied from the pointer below, so no restore belongs here.
        audio_->SetMuted(false);
        repaint = true;
    }

    const float level = std::clamp((xDip - layout_.track.left) / span, 0.0f, 1.0f);
    if (std::fabs(level - audio_->Level()) > kLevelEpsilon) {
        if (audio_->SetLevel(level)) repaint = true;
    }
    if (repaint) Paint();
}

void VolumePopover::ChooseOutput(int row) {
    if (!audio_ || row < 0 || row >= static_cast<int>(outputs_.size())) return;
    if (outputs_[static_cast<size_t>(row)].active) return;

    if (!audio_->SetDefaultOutput(outputs_[static_cast<size_t>(row)].id)) {
        core::Log(L"volume: could not switch output");
    }
    // Whether or not it took, show what Windows says is the default now.
    ReadOutputs();
    Paint();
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
            ComPtr<ID2D1SolidColorBrush> background, border, group, accent, dim, knob, hover;
            context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
            context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
            context->CreateSolidColorBrush(th::GroupBg, group.GetAddressOf());
            context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
            context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
            context->CreateSolidColorBrush(th::Text, knob.GetAddressOf());
            context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());

            // Half the stroke would be clipped if the border sat on the surface edge.
            const float half = kStrokeWidth * 0.5f;
            const D2D1_ROUNDED_RECT panel = ui::RoundedRect(
                D2D1::RectF(half, half, width - half, height - half), kRadius);
            ui::FillPill(context, background.Get(), panel);
            ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

            // The mute button reads as muted by both glyph and colour.
            ui::DrawGlyph(context, muted ? th::glyph::Mute : th::glyph::Volume, icons_.Get(),
                          muted ? accent.Get() : dim.Get(), layout_.mute);

            const D2D1_RECT_F& track = layout_.track;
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

            for (size_t i = 0; i < layout_.rows.size() && i < outputs_.size(); ++i) {
                const D2D1_RECT_F& row = layout_.rows[i];
                const core::AudioOutput& output = outputs_[i];
                const bool hot = hover_ == static_cast<int>(i);
                if (hot) ui::FillPill(context, hover.Get(), ui::RoundedRect(row, kRowRadius));

                const D2D1_RECT_F text = D2D1::RectF(row.left + kRowTextInset, row.top,
                                                     row.right - kDotColumn, row.bottom);
                const std::wstring& name = output.name;
                context->DrawText(name.c_str(), static_cast<UINT32>(name.size()), label_.Get(),
                                  text, output.active || hot ? knob.Get() : dim.Get(),
                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
                // The same accent dot the Bluetooth list puts on a connected device.
                if (output.active) {
                    ui::DrawDot(context, accent.Get(),
                                D2D1::Point2F(row.right - kRowTextInset - kDotRadius,
                                              (row.top + row.bottom) * 0.5f),
                                kDotRadius);
                }
            }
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
        if (Inside(layout_.mute, xDip, yDip)) {
            ToggleMute();
            return 0;
        }
        if (Inside(layout_.trackHit, xDip, yDip)) {
            SetCapture(hwnd_);
            dragging_ = true;
            SetLevelAt(xDip);
            return 0;
        }
        const int row = layout_.RowAt(xDip, yDip);
        if (row >= 0) {
            ChooseOutput(row);
            return 0;
        }
        break;
    }
    case WM_MOUSEMOVE:
        if (dragging_) {
            SetLevelAt(xDip);
            return 0;
        }
        {
            if (!trackingLeave_) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
                trackingLeave_ = TrackMouseEvent(&track) != FALSE;
            }
            const int row = layout_.RowAt(xDip, yDip);
            if (row != hover_) {
                hover_ = row;
                Paint();
            }
        }
        break;
    case WM_MOUSELEAVE:
        trackingLeave_ = false;
        if (hover_ != -1) {
            hover_ = -1;
            Paint();
        }
        return 0;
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
                audio_->SetMuted(false);
                repaint = true;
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

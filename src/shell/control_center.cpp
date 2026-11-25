#include "shell/control_center.h"

#include <algorithm>
#include <cmath>
#include <cwchar>

#include "core/log.h"
#include "platform/appearance.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kClassName[] = L"BrumaControlCenter";
constexpr UINT_PTR kMotionTimer = 1;
constexpr UINT kMotionSlackMs = 20;

// Geometry in DIPs; the grid itself comes from ui::ComputeControlCenterLayout.
constexpr float kRadius = 16.0f;
constexpr float kModuleRadius = 12.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kBadgeDip = 32.0f;
constexpr float kInsetDip = 12.0f;
constexpr float kTextGapDip = 10.0f;
constexpr float kChevronDip = 28.0f;
constexpr float kSliderIconDip = 26.0f;
constexpr float kTrackHeightDip = 6.0f;
constexpr float kTrackRadius = 3.0f;
constexpr float kKnobRadius = 7.0f;
constexpr float kLevelEpsilon = 1e-4f;
constexpr float kIconFontDip = 16.0f;
constexpr float kChevronFontDip = 12.0f;
constexpr float kWheelStepDip = 40.0f;

D2D1_RECT_F SliderIconRect(const D2D1_RECT_F& module) {
    const float midY = (module.top + module.bottom) * 0.5f;
    return D2D1::RectF(module.left + kInsetDip, midY - kSliderIconDip * 0.5f,
                       module.left + kInsetDip + kSliderIconDip, midY + kSliderIconDip * 0.5f);
}

// `detail` keeps the track clear of the chevron that opens the slider's own panel.
D2D1_RECT_F SliderTrack(const D2D1_RECT_F& module, bool detail) {
    const float midY = (module.top + module.bottom) * 0.5f;
    return D2D1::RectF(SliderIconRect(module).right + kTextGapDip, midY - kTrackHeightDip * 0.5f,
                       module.right - kInsetDip - (detail ? kChevronDip : 0.0f),
                       midY + kTrackHeightDip * 0.5f);
}

// The circle holding a tile's icon. Pressing it switches the tile; pressing the
// rest of a tile that has a detail panel opens that panel.
D2D1_RECT_F BadgeRect(const D2D1_RECT_F& module) {
    const float midY = (module.top + module.bottom) * 0.5f;
    return D2D1::RectF(module.left + kInsetDip, midY - kBadgeDip * 0.5f,
                       module.left + kInsetDip + kBadgeDip, midY + kBadgeDip * 0.5f);
}

bool InsideBadge(const D2D1_RECT_F& module, float x, float y) {
    const D2D1_RECT_F badge = BadgeRect(module);
    const float radius = kBadgeDip * 0.5f;
    const float dx = x - (badge.left + radius);
    const float dy = y - (badge.top + radius);
    return dx * dx + dy * dy <= radius * radius;
}

// The chevron drawn on a tile's right edge, marking that the tile opens a panel.
D2D1_RECT_F ChevronRect(const D2D1_RECT_F& module) {
    return D2D1::RectF(module.right - kChevronDip, module.top, module.right, module.bottom);
}

// The bar slot whose panel lists the details of a tile, or None for a tile that
// is only a switch.
Slot DetailSlot(core::ControlId id) {
    switch (id) {
    case core::ControlId::Wifi:
        return Slot::Network;
    case core::ControlId::Bluetooth:
        return Slot::Bluetooth;
    case core::ControlId::Volume:
        return Slot::Volume; // the output list lives in the volume panel
    default:
        return Slot::None;
    }
}

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x <= rect.right && y >= rect.top && y <= rect.bottom;
}

// Honours Windows' "Animation effects" switch, so reduced motion is respected.
bool AnimationsEnabled() {
    BOOL enabled = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0);
    return enabled != FALSE;
}

bool MakeFormat(IDWriteFactory* factory, const wchar_t* family, float size,
                DWRITE_TEXT_ALIGNMENT align, DWRITE_PARAGRAPH_ALIGNMENT paragraph,
                ComPtr<IDWriteTextFormat>& out) {
    return SUCCEEDED(factory->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                               DWRITE_FONT_STYLE_NORMAL,
                                               DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                               out.GetAddressOf())) &&
           SUCCEEDED(out->SetTextAlignment(align)) &&
           SUCCEEDED(out->SetParagraphAlignment(paragraph));
}

} // namespace

bool ControlCenter::State::operator==(const State& other) const {
    return wifiAvailable == other.wifiAvailable && wifiOn == other.wifiOn &&
           bluetooth == other.bluetooth && dark == other.dark && micMuted == other.micMuted &&
           quiet == other.quiet && brightnessAvailable == other.brightnessAvailable &&
           std::fabs(brightness - other.brightness) <= kLevelEpsilon &&
           notifications == other.notifications && std::fabs(level - other.level) <= kLevelEpsilon;
}

bool ControlCenter::Create(gfx::Device& device, HINSTANCE instance, platform::Audio& audio,
                           platform::Radio& radio, platform::Bluetooth& bluetooth,
                           platform::Notifications& notifications, ToastBanner& toast,
                           platform::Brightness& brightness) {
    toast_ = &toast;
    brightness_ = &brightness;
    device_ = &device;
    audio_ = &audio;
    radio_ = &radio;
    bluetooth_ = &bluetooth;
    notifications_ = &notifications;
    Rebuild();

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    // The label hugs the line above the middle of the tile and the status the line
    // below, so the pair stays centred whatever the tile height.
    if (!MakeFormat(dwrite_.Get(), th::IconFont, kIconFontDip, DWRITE_TEXT_ALIGNMENT_CENTER,
                    DWRITE_PARAGRAPH_ALIGNMENT_CENTER, icons_) ||
        !MakeFormat(dwrite_.Get(), th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_FAR, label_) ||
        !MakeFormat(dwrite_.Get(), th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING,
                    DWRITE_PARAGRAPH_ALIGNMENT_NEAR, status_) ||
        !MakeFormat(dwrite_.Get(), th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_TRAILING,
                    DWRITE_PARAGRAPH_ALIGNMENT_NEAR, age_)) {
        return false;
    }
    age_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    label_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    status_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // No WS_EX_NOACTIVATE: like every bar panel it takes the foreground, which is
    // what closes it on a click away and routes Escape to it.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP,
                            kClassName, L"BrumaControlCenter", WS_POPUP, 0, 0, 0, 0, nullptr,
                            nullptr, instance, this);
    return hwnd_ != nullptr;
}

float ControlCenter::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

void ControlCenter::Rebuild() {
    controls_.clear();
    for (const core::ControlModule& module : core::DefaultControls()) {
        // No display answers brightness: the slider would do nothing, so it is not
        // offered at all.
        if (module.id == core::ControlId::Brightness && !(brightness_ && brightness_->Available())) {
            continue;
        }
        controls_.push_back(module);
    }
    layout_ = ui::ComputeControlCenterLayout(controls_.data(), static_cast<int>(controls_.size()));
}

ControlCenter::State ControlCenter::Read() const {
    State state;
    state.wifiAvailable = radio_ && radio_->Available();
    state.wifiOn = radio_ && radio_->IsOn();
    state.bluetooth = bluetooth_ ? bluetooth_->Adapter() : core::BluetoothAdapterState::Unavailable;
    state.dark = platform::AppsUseDarkTheme();
    state.micMuted = audio_ && audio_->MicMuted();
    state.quiet = toast_ && toast_->Quiet();
    state.brightnessAvailable = brightness_ && brightness_->Available();
    state.brightness = state.brightnessAvailable ? brightness_->Level() : 0.0f;
    // A muted endpoint must read as silence, like the bar's own volume panel.
    state.level = (!audio_ || audio_->Muted()) ? 0.0f : audio_->Level();
    state.notifications = notifications_ ? notifications_->Revision() : 0;
    return state;
}

bool ControlCenter::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    (void)iconPx;
    if (!hwnd_ || !device_) return false;

    // Brightness can change from the keyboard or the monitor itself; ask again, and
    // show the slider only if a display answered.
    if (brightness_) brightness_->Refresh();
    Rebuild();

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };

    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    // Right-aligned with the bar's own margin, just below it.
    int left = barPx.right - px(th::BarMarginX) - widthPx;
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
    hover_ = -1;
    pressed_ = -1;
    scroll_ = 0.0f;
    Paint();
    const bool animate = AnimationsEnabled();
    if (surface_.Valid()) {
        surface_.SetMotion(*device_, animate ? 0.0f : 1.0f,
                           animate ? th::motion::PanelScaleFrom : 1.0f);
    }
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    platform::BringToFront(hwnd_);

    visible_ = surface_.Valid();
    if (visible_ && animate) BeginMotion(Phase::Opening);
    return visible_;
}

void ControlCenter::Hide() {
    if (!visible_) return;
    if (GetCapture() == hwnd_) ReleaseCapture();
    dragging_ = false;
    pressed_ = -1;
    hover_ = -1;
    visible_ = false;

    if (AnimationsEnabled() && IsWindowVisible(hwnd_)) {
        BeginMotion(Phase::Closing);
        return;
    }
    KillTimer(hwnd_, kMotionTimer);
    phase_ = Phase::Idle;
    ShowWindow(hwnd_, SW_HIDE);
}

void ControlCenter::BeginMotion(Phase phase) {
    const bool opening = phase == Phase::Opening;
    const int durationMs = opening ? th::motion::PanelOpenMs : th::motion::PanelCloseMs;
    if (!surface_.Animate(*device_, opening, durationMs, th::motion::PanelScaleFrom)) {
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

void ControlCenter::EndMotion() {
    KillTimer(hwnd_, kMotionTimer);
    const Phase finished = phase_;
    phase_ = Phase::Idle;
    if (finished == Phase::Closing) ShowWindow(hwnd_, SW_HIDE);
}

void ControlCenter::Tick() {
    if (!visible_) return;
    if (!(Read() == painted_)) Paint();
}

void ControlCenter::Activate(const core::ControlModule& module) {
    switch (module.id) {
    case core::ControlId::Wifi:
        if (radio_ && radio_->Available()) radio_->SetOn(!radio_->IsOn());
        break;
    case core::ControlId::Bluetooth:
        if (bluetooth_ && bluetooth_->Adapter() != core::BluetoothAdapterState::Unavailable) {
            bluetooth_->SetAdapterOn(bluetooth_->Adapter() == core::BluetoothAdapterState::Off);
        }
        break;
    case core::ControlId::DarkMode:
        platform::SetDarkTheme(!platform::AppsUseDarkTheme());
        break;
    case core::ControlId::Mic:
        if (audio_) audio_->ToggleMic();
        break;
    case core::ControlId::Quiet:
        if (toast_) toast_->SetQuiet(!toast_->Quiet());
        break;
    case core::ControlId::Brightness:
        break; // the slider is the whole control; its icon does nothing
    case core::ControlId::Volume:
        if (audio_) audio_->ToggleMute();
        break;
    }
    Paint();
}

void ControlCenter::SetLevelAt(float xDip) {
    if (dragIndex_ < 0 || dragIndex_ >= static_cast<int>(controls_.size()) ||
        dragIndex_ >= static_cast<int>(layout_.modules.size())) {
        return;
    }
    const D2D1_RECT_F track =
        SliderTrack(layout_.modules[static_cast<size_t>(dragIndex_)],
                    DetailSlot(controls_[static_cast<size_t>(dragIndex_)].id) != Slot::None);
    const float span = track.right - track.left;
    if (span <= 0.0f) return;
    const float picked = std::clamp((xDip - track.left) / span, 0.0f, 1.0f);

    if (controls_[static_cast<size_t>(dragIndex_)].id == core::ControlId::Brightness) {
        if (brightness_) {
            brightness_->SetLevel(picked);
            Paint();
        }
        return;
    }
    if (!audio_) return;

    // Picking a level is an explicit request for sound, so a muted endpoint unmutes.
    bool repaint = false;
    if (audio_->Muted()) {
        audio_->SetMuted(false);
        repaint = true;
    }
    if (std::fabs(picked - audio_->Level()) > kLevelEpsilon && audio_->SetLevel(picked)) {
        repaint = true;
    }
    if (repaint) Paint();
}

void ControlCenter::Paint() {
    if (!device_ || !hwnd_) return;

    RECT client{};
    GetClientRect(hwnd_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, client.right, client.bottom, Dpi())) return;
    } else if (!surface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    const State state = Read();
    const std::vector<core::NotificationEntry> items =
        notifications_ ? notifications_->Items() : std::vector<core::NotificationEntry>{};
    const platform::NotificationAccess access =
        notifications_ ? notifications_->Access() : platform::NotificationAccess::Unknown;
    const int count = static_cast<int>(items.size());
    scroll_ = layout_.notifications.ClampScroll(scroll_, count);
    FILETIME clock{};
    GetSystemTimeAsFileTime(&clock);
    const long long now = (static_cast<long long>(clock.dwHighDateTime) << 32) | clock.dwLowDateTime;

    const bool drawn =
        surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
            ComPtr<ID2D1SolidColorBrush> background, border, tile, accent, accentSoft, hover, text,
                dim;
            context->CreateSolidColorBrush(th::BarBg, background.GetAddressOf());
            context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
            context->CreateSolidColorBrush(th::GroupBg, tile.GetAddressOf());
            context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
            context->CreateSolidColorBrush(th::AccentSoft, accentSoft.GetAddressOf());
            context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());
            context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
            context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());

            const float half = kStrokeWidth * 0.5f;
            const D2D1_ROUNDED_RECT panel =
                ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), kRadius);
            ui::FillPill(context, background.Get(), panel);
            ui::StrokePill(context, border.Get(), panel, kStrokeWidth);

            const auto drawText = [&](const wchar_t* value, IDWriteTextFormat* format,
                                      const D2D1_RECT_F& rect, ID2D1Brush* brush) {
                context->DrawText(value, static_cast<UINT32>(std::wcslen(value)), format, rect,
                                  brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            };

            for (size_t i = 0; i < controls_.size() && i < layout_.modules.size(); ++i) {
                const core::ControlModule& module = controls_[i];
                const D2D1_RECT_F& rect = layout_.modules[i];
                const float midY = (rect.top + rect.bottom) * 0.5f;
                const int index = static_cast<int>(i);

                // Pressed reads deeper than hover, and both sit on the resting tile.
                ID2D1Brush* fill = pressed_ == index  ? accentSoft.Get()
                                   : hover_ == index ? hover.Get()
                                                     : tile.Get();
                ui::FillPill(context, fill, ui::RoundedRect(rect, kModuleRadius));

                if (module.kind == core::ControlKind::Slider) {
                    const bool isVolume = module.id == core::ControlId::Volume;
                    const float sliderLevel = isVolume ? state.level : state.brightness;
                    const bool silent = isVolume && state.level <= platform::Audio::kSilentLevel;
                    const wchar_t* sliderGlyph = !isVolume ? th::glyph::Brightness
                                                 : silent  ? th::glyph::Mute
                                                           : th::glyph::Volume;
                    ui::DrawGlyph(context, sliderGlyph, icons_.Get(),
                                  silent ? accent.Get() : dim.Get(), SliderIconRect(rect));

                    const bool sliderDetail = DetailSlot(module.id) != Slot::None;
                    const D2D1_RECT_F track = SliderTrack(rect, sliderDetail);
                    if (sliderDetail && onDetail_) {
                        ui::DrawGlyph(context, th::glyph::ChevronRight, icons_.Get(), dim.Get(),
                                      ChevronRect(rect));
                    }
                    ui::FillPill(context, background.Get(),
                                 ui::RoundedRect(track, kTrackRadius));
                    const float knobX = track.left + sliderLevel * (track.right - track.left);
                    if (knobX > track.left) {
                        ui::FillPill(context, accent.Get(),
                                     ui::RoundedRect(D2D1::RectF(track.left, track.top, knobX,
                                                                 track.bottom),
                                                     kTrackRadius));
                    }
                    ui::DrawDot(context, text.Get(), D2D1::Point2F(knobX, midY), kKnobRadius);
                    continue;
                }

                const wchar_t* glyph = th::glyph::Wifi;
                const wchar_t* label = L"";
                const wchar_t* status = L"";
                bool on = false;
                bool enabled = true;
                switch (module.id) {
                case core::ControlId::Wifi:
                    glyph = th::glyph::Wifi;
                    label = L"Wi-Fi";
                    enabled = state.wifiAvailable;
                    on = state.wifiAvailable && state.wifiOn;
                    status = !enabled ? L"Unavailable" : on ? L"On" : L"Off";
                    break;
                case core::ControlId::Bluetooth:
                    glyph = th::glyph::Bluetooth;
                    label = L"Bluetooth";
                    enabled = state.bluetooth != core::BluetoothAdapterState::Unavailable;
                    on = state.bluetooth == core::BluetoothAdapterState::On;
                    status = !enabled ? L"Unavailable" : on ? L"On" : L"Off";
                    break;
                case core::ControlId::DarkMode:
                    glyph = th::glyph::Moon;
                    label = L"Dark mode";
                    on = state.dark;
                    status = on ? L"On" : L"Off";
                    break;
                case core::ControlId::Mic:
                    glyph = th::glyph::Microphone;
                    label = L"Microphone";
                    on = !state.micMuted;
                    status = on ? L"On" : L"Muted";
                    break;
                case core::ControlId::Quiet:
                    glyph = state.quiet ? th::glyph::BellOff : th::glyph::Bell;
                    label = L"Do Not Disturb";
                    on = state.quiet;
                    status = on ? L"On" : L"Off";
                    break;
                case core::ControlId::Brightness:
                case core::ControlId::Volume:
                    break;
                }

                const D2D1_RECT_F badge = BadgeRect(rect);
                // The resting badge is darker than every tile state, so it reads on
                // hover and pressed as well.
                ui::FillPill(context, on ? accent.Get() : background.Get(),
                             ui::RoundedRect(badge, kBadgeDip * 0.5f));
                ui::DrawGlyph(context, glyph, icons_.Get(),
                              on ? background.Get() : (enabled ? text.Get() : dim.Get()), badge);

                const bool hasDetail = DetailSlot(module.id) != Slot::None && enabled;
                const float textLeft = badge.right + kTextGapDip;
                const float textRight = hasDetail ? ChevronRect(rect).left : rect.right - kInsetDip;
                drawText(label, label_.Get(), D2D1::RectF(textLeft, rect.top, textRight, midY),
                         enabled ? text.Get() : dim.Get());
                drawText(status, status_.Get(),
                         D2D1::RectF(textLeft, midY, textRight, rect.bottom), dim.Get());

                if (hasDetail) {
                    ui::DrawGlyph(context, th::glyph::ChevronRight, icons_.Get(), dim.Get(),
                                  ChevronRect(rect));
                }
            }

            // Notification history: a header with Clear all, then the scrolling list.
            const ui::NotificationListLayout& list = layout_.notifications;
            const D2D1_RECT_F title = D2D1::RectF(list.header.left + 2.0f, list.header.top + 6.0f,
                                                  list.clearAll.left, list.header.bottom);
            const std::wstring heading =
                count > 0 ? L"Notifications · " + std::to_wstring(count) : L"Notifications";
            drawText(heading.c_str(), status_.Get(), title, text.Get());
            if (count > 0) {
                drawText(L"Clear all", age_.Get(),
                         D2D1::RectF(list.clearAll.left, list.clearAll.top + 6.0f,
                                     list.clearAll.right - 2.0f, list.clearAll.bottom),
                         accent.Get());
            }

            if (count == 0) {
                const wchar_t* empty = access == platform::NotificationAccess::Denied
                                           ? L"Notification access is off for apps like Bruma"
                                           : L"No notifications";
                drawText(empty, status_.Get(),
                         D2D1::RectF(list.list.left + 2.0f, list.list.top + 4.0f, list.list.right,
                                     list.list.bottom),
                         dim.Get());
                return;
            }

            context->PushAxisAlignedClip(list.list, D2D1_ANTIALIAS_MODE_ALIASED);
            for (int i = 0; i < count; ++i) {
                const D2D1_RECT_F row = list.Row(i, scroll_);
                if (row.bottom < list.list.top || row.top > list.list.bottom) continue;

                const core::NotificationEntry& entry = items[static_cast<size_t>(i)];
                ui::FillPill(context, tile.Get(), ui::RoundedRect(row, kModuleRadius));

                const D2D1_RECT_F close = list.Close(i, scroll_);
                const float textLeft = row.left + kInsetDip;
                const float textRight = close.left - 4.0f;
                const std::wstring age = core::FormatAge(now, entry.time);
                drawText(entry.app.c_str(), status_.Get(),
                         D2D1::RectF(textLeft, row.top + 7.0f, textRight - 44.0f, row.top + 22.0f),
                         dim.Get());
                drawText(age.c_str(), age_.Get(),
                         D2D1::RectF(textRight - 44.0f, row.top + 7.0f, textRight, row.top + 22.0f),
                         dim.Get());
                drawText(entry.title.c_str(), status_.Get(),
                         D2D1::RectF(textLeft, row.top + 22.0f, textRight, row.top + 38.0f),
                         text.Get());
                drawText(entry.body.c_str(), status_.Get(),
                         D2D1::RectF(textLeft, row.top + 38.0f, textRight, row.top + 54.0f),
                         dim.Get());
                ui::DrawGlyph(context, th::glyph::Dismiss, icons_.Get(), dim.Get(), close);
            }
            context->PopAxisAlignedClip();
        });

    if (drawn) painted_ = state;
}

LRESULT CALLBACK ControlCenter::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<ControlCenter*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<ControlCenter*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT ControlCenter::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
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
    case WM_MOUSEMOVE: {
        if (dragging_) {
            SetLevelAt(xDip);
            return 0;
        }
        if (!tracking_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            tracking_ = TrackMouseEvent(&track) != FALSE;
        }
        const int index = layout_.ModuleAt(xDip, yDip);
        if (index != hover_) {
            hover_ = index;
            Paint();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        if (hover_ != -1) {
            hover_ = -1;
            Paint();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        const int index = layout_.ModuleAt(xDip, yDip);
        if (index < 0 || index >= static_cast<int>(controls_.size())) break;

        // Captured so the release lands here even when the pointer left the tile.
        SetCapture(hwnd_);
        const core::ControlModule& module = controls_[static_cast<size_t>(index)];
        if (module.kind == core::ControlKind::Slider) {
            const D2D1_RECT_F& rect = layout_.modules[static_cast<size_t>(index)];
            if (Inside(SliderIconRect(rect), xDip, yDip)) {
                pressed_ = index;
                Paint();
                return 0;
            }
            const bool sliderDetail = DetailSlot(module.id) != Slot::None && onDetail_;
            if (sliderDetail && Inside(ChevronRect(rect), xDip, yDip)) {
                pressed_ = index;
                Paint();
                return 0;
            }
            const D2D1_RECT_F track = SliderTrack(rect, sliderDetail);
            if (xDip < track.left - kKnobRadius || xDip > track.right + kKnobRadius) {
                ReleaseCapture();
                break;
            }
            dragging_ = true;
            dragIndex_ = index;
            SetLevelAt(xDip);
            return 0;
        }
        pressed_ = index;
        Paint();
        return 0;
    }
    case WM_LBUTTONUP: {
        if (dragging_) {
            dragging_ = false;
            dragIndex_ = -1;
            ReleaseCapture();
            return 0;
        }

        // The notification history: Clear all, or the dismiss button on one row.
        if (pressed_ < 0 && notifications_) {
            const auto items = notifications_->Items();
            const int count = static_cast<int>(items.size());
            const ui::NotificationListLayout& list = layout_.notifications;
            if (count > 0 && Inside(list.clearAll, xDip, yDip)) {
                notifications_->DismissAll();
                scroll_ = 0.0f;
                Paint();
                return 0;
            }
            const int row = list.CloseAt(xDip, yDip, scroll_, count);
            if (row >= 0) {
                notifications_->Dismiss(items[static_cast<size_t>(row)].id);
                Paint();
                return 0;
            }
        }
        if (pressed_ < 0) break;

        // Acts on release, and only when still over the tile that was pressed.
        const int pressed = pressed_;
        pressed_ = -1;
        ReleaseCapture();
        if (layout_.ModuleAt(xDip, yDip) != pressed) {
            Paint();
            return 0;
        }

        const core::ControlModule& module = controls_[static_cast<size_t>(pressed)];
        const D2D1_RECT_F& rect = layout_.modules[static_cast<size_t>(pressed)];
        // A slider is pressed on its icon (mute) or on its chevron (its panel).
        if (module.kind == core::ControlKind::Slider) {
            const Slot panel = DetailSlot(module.id);
            if (panel != Slot::None && onDetail_ && Inside(ChevronRect(rect), xDip, yDip)) {
                onDetail_(panel);
                return 0;
            }
            Activate(module);
            return 0;
        }

        // A tile with a panel opens it from anywhere but the icon circle, which
        // switches the tile. The panel is only offered while the tile's radio
        // exists, like the chevron; without it the whole tile just switches.
        const State state = Read();
        const bool available = module.id == core::ControlId::Wifi
                                   ? state.wifiAvailable
                                   : state.bluetooth != core::BluetoothAdapterState::Unavailable;
        const Slot detail = DetailSlot(module.id);
        if (detail != Slot::None && available && onDetail_ && !InsideBadge(rect, xDip, yDip)) {
            onDetail_(detail);
            return 0;
        }
        Activate(module);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        // Wheel coordinates are screen pixels, unlike every other mouse message.
        POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        ScreenToClient(hwnd_, &point);
        const float wheelX = static_cast<float>(point.x) * scale;
        const float wheelY = static_cast<float>(point.y) * scale;
        const ui::NotificationListLayout& list = layout_.notifications;
        if (!notifications_ || !Inside(list.bounds, wheelX, wheelY)) break;

        const float notches =
            static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / static_cast<float>(WHEEL_DELTA);
        const int count = static_cast<int>(notifications_->Items().size());
        const float next = list.ClampScroll(scroll_ - notches * kWheelStepDip, count);
        if (next != scroll_) {
            scroll_ = next;
            Paint();
        }
        return 0;
    }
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

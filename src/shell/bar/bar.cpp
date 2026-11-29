#include "shell/bar/bar.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwchar>

#include "core/i18n.h"
#include "core/marquee.h"
#include "core/names.h"
#include "core/privacy.h"

#include "ui/battery_icon.h"
#include "ui/media_panel_layout.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

using core::i18n::Tr;

namespace {
// How fast the collapsed island grows to a line of lyrics, in DIPs per millisecond, and
// the width under which, with no line, it is taken as back to the title.
constexpr float kLyricGrowPerMs = 1.8f;
constexpr float kLyricMinGrow = 2.0f;
// What the time left takes, with its gap, when the karaoke sits beside it on a timer.
constexpr float kTimerChipDip = 56.0f;
constexpr float kTimerChipHoursExtra = 16.0f; // "1:04:53" needs more than "4:53"


const wchar_t* const kSystemGlyphs[] = {th::glyph::Volume, th::glyph::Network,
                                        th::glyph::Microphone, th::glyph::Bluetooth,
                                        th::glyph::Settings, L"", th::glyph::Keyboard, th::glyph::Eyedropper};
constexpr int kSystemGlyphCount = 8;
constexpr int kVolumeIndex = 0;
constexpr int kNetworkIndex = 1;
constexpr int kMicIndex = 2;
constexpr int kBluetoothIndex = 3;
constexpr int kSettingsIndex = 4;
constexpr int kBatteryIndex = 5; // drawn, not a glyph
constexpr int kInputIndex = 6;   // the keyboard layout menu; after the microphone when shown
constexpr int kPickerIndex = 7;  // the colour picker; after the keyboard when shown

// The dots in the collapsed island that tell how many media sources there are.
constexpr float kSourceDotRadius = 1.6f;
constexpr float kMicDotRadius = 3.0f;
// The room asked for the title of the collapsed island; it takes what lies free, up to this.
constexpr float kCaptionAskDip = 176.0f;
constexpr float kNoticeMaxDip = 320.0f;
// The ticker fades out over this much at each end of its box.
constexpr float kMarqueeFadeDip = 12.0f;
constexpr float kMicDotHit = 8.0f;
constexpr float kMicDotOffset = 5.0f; // from the island's right edge to the dot's centre
constexpr float kSourceDotStep = 5.5f;

// The constants above name items, not positions. With the battery shown (six
// icons) it sits before settings, so only the power button comes after the
// control centre; with fewer icons the battery is gone and the rest keep their order.
constexpr int kWithBattery[] = {kVolumeIndex, kNetworkIndex, kMicIndex,
                                kBluetoothIndex, kBatteryIndex, kSettingsIndex};

constexpr int kWithKeyboard[] = {kVolumeIndex, kNetworkIndex, kMicIndex, kInputIndex,
                                 kBluetoothIndex, kBatteryIndex, kSettingsIndex};

constexpr int kWithPicker[] = {kVolumeIndex, kNetworkIndex, kMicIndex, kInputIndex, kPickerIndex,
                                kBluetoothIndex, kBatteryIndex, kSettingsIndex};

int ItemAt(int position, int count) {
    if (count >= 8) return kWithPicker[position];
    if (count >= 7) return kWithKeyboard[position];
    return count >= 6 ? kWithBattery[position] : position;
}

// Position of an item in a row of `count` icons, or -1 when it is not shown.
int PositionOf(int item, int count) {
    for (int i = 0; i < count && i < kSystemGlyphCount; ++i) {
        if (ItemAt(i, count) == item) return i;
    }
    return -1;
}

// Where each clickable slot sits in the system pill; the one place that maps the
// two.
struct SlotIcon {
    Slot slot;
    int index;
};
constexpr SlotIcon kSlotIcons[] = {{Slot::Volume, kVolumeIndex},
                                   {Slot::Network, kNetworkIndex},
                                   {Slot::Mic, kMicIndex},
                                   {Slot::Bluetooth, kBluetoothIndex},
                                   {Slot::Settings, kSettingsIndex},
                                   {Slot::Battery, kBatteryIndex},
                                   {Slot::Input, kInputIndex},
                                   {Slot::Picker, kPickerIndex}};
constexpr float kHitSize = 26.0f;
constexpr float kHoverRadius = 8.0f;
// Room between the idle island's edge and its text.
constexpr float kIdlePadX = 10.0f;
constexpr float kStateDotRadius = 2.5f;

// The battery slot is wider than a glyph slot (the layout adds the room): the
// picture sits at its left edge and the percentage follows it.
constexpr float kBatteryWidth = 17.0f;
constexpr float kBatteryHeight = 9.0f;
constexpr float kBatteryTextGap = 5.0f;

// Muted-microphone slash: 1.5 DIP wide, inset from the glyph slot so it clears
// the microphone outline instead of running into the slot edges.
constexpr float kMicSlashWidth = 1.5f;
constexpr float kMicSlashInset = 2.0f;

// A level this close to zero is silence, so the icon matches a muted endpoint.
constexpr float kSilentLevel = 0.012f;

const wchar_t* NetworkGlyph(core::LinkState state) {
    switch (state) {
    case core::LinkState::Ethernet:
        return th::glyph::Ethernet;
    case core::LinkState::Wifi:
        return th::glyph::Wifi;
    case core::LinkState::NoInternet:
    case core::LinkState::Disconnected:
        break;
    }
    return th::glyph::Network;
}

} // namespace

bool Bar::Init(gfx::Device& device, platform::Audio& audio, platform::Network& network) {
    (void)device;
    audio_ = &audio;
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

    if (!make(th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING, ui_)) return false;
    if (!make(th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_TRAILING, clock_)) return false;
    if (!make(th::IconFont, th::IconSize, DWRITE_TEXT_ALIGNMENT_CENTER, icons_)) return false;
    if (!make(th::UiFont, 9.0f, DWRITE_TEXT_ALIGNMENT_CENTER, initialsFormat_)) return false;
    if (!make(th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING, mediaText_)) return false;
    if (!make(th::UiFont, th::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING, mediaTicker_)) return false;
    mediaTicker_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    ui_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    // The clock must trim with an ellipsis instead of wrapping into a second line
    // (and getting cut) when a locale produces a longer string.
    clock_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
    ComPtr<IDWriteInlineObject> ellipsis;
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(clock_.Get(), ellipsis.GetAddressOf()))) {
        clock_->SetTrimming(&trimming, ellipsis.Get());
    }
    // A long title ends in an ellipsis too.
    mediaText_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    ComPtr<IDWriteInlineObject> mediaEllipsis;
    if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(mediaText_.Get(), mediaEllipsis.GetAddressOf()))) {
        mediaText_->SetTrimming(&trimming, mediaEllipsis.Get());
    }

    Tick();
    return true;
}

// The text width asked of the collapsed island: the lyric's, and room for the timer's chip
// where it sits beside the text.
// The room of a timer's ring and time beside the island's text; hours need a little more.
// What follows the time of a timer that has the island: its label, and how many others
// ring as well.
std::wstring Bar::TimerExtra() const {
    std::wstring extra = timer_.label;
    if (timer_.moreRinging > 0) {
        if (!extra.empty()) extra += L" ";
        extra += L"+" + std::to_wstring(timer_.moreRinging);
    }
    return extra;
}

float Bar::TimerChipDip() const {
    return kTimerChipDip + (timer_.time.size() > 5 ? kTimerChipHoursExtra : 0.0f);
}

float Bar::MediaTextAsk() const {
    if (NoticeUp()) return noticeAsk_;
    if (HasTimerChip()) {
        return (std::max)(lyricWidth_, kCaptionAskDip) + TimerChipDip();
    }
    if (lyricWidth_ > 0.0f && ShowsTimer() && !timer_.ringing) return lyricWidth_ + TimerChipDip();
    if (ShowsTimer()) {
        // Room for the label and the "+N" beside the time, a little per character.
        const float label = (std::min)(7.0f * static_cast<float>(TimerExtra().size()), 120.0f);
        return label > 0.0f ? TimerChipDip() + label : 0.0f;
    }
    return media_.active ? (std::max)(lyricWidth_, kCaptionAskDip) : lyricWidth_;
}

D2D1_RECT_F Bar::CaptionBox(const ui::BarLayout& layout) const {
    D2D1_RECT_F box = layout.mediaText;
    if (HasTimerChip()) box.left += TimerChipDip();
    return box;
}

bool Bar::MarqueeActive() const {
    if (NoticeUp() || !media_.active || ShowsTimer() || !lyric_.empty() || captionWidth_ <= 0.0f) return false;
    const ui::BarLayout layout = Layout();
    if (!layout.content.media) return false;
    const D2D1_RECT_F box = CaptionBox(layout);
    return captionWidth_ > box.right - box.left;
}

ui::BarLayout Bar::Layout() const {
    return ui::ComputeBarLayout(widthDip_, heightDip_, static_cast<int>(trayIcons_.size()),
                                trayMore_, ui::LeftSpec{showAppName_ ? appNameWidth_ : 0.0f, showDesktopDots_ ? desktops_ : 0},
                                idleWidth_, MediaTextAsk());
}

bool Bar::SetAppName(const std::wstring& name) {
    if (name == appName_) return false;
    appName_ = name;
    appNameWidth_ = 0.0f;
    if (!name.empty() && dwrite_ && ui_) {
        ComPtr<IDWriteTextLayout> measure;
        if (SUCCEEDED(dwrite_->CreateTextLayout(name.c_str(), static_cast<UINT32>(name.size()),
                                                ui_.Get(), 1000.0f, 40.0f,
                                                measure.GetAddressOf()))) {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(measure->GetMetrics(&metrics))) {
                appNameWidth_ = std::ceil(metrics.widthIncludingTrailingWhitespace) + 1.0f;
            }
        }
    }
    return true;
}

bool Bar::SetAccountName(const std::wstring& name) {
    const std::wstring initials = core::Initials(name);
    if (initials == initials_) return false;
    initials_ = initials;
    return true;
}

void Bar::SetAvatar(std::vector<std::uint8_t> bgra, int px) {
    avatarPixels_ = std::move(bgra);
    avatarPx_ = px;
    avatarBitmap_.Reset();
}

bool Bar::SetMedia(const core::MediaState& state) {
    if (state == media_) return false;
    media_ = state;
    // The title's width and the moment it began to show, for the ticker.
    const std::wstring caption = core::MediaCaption(media_);
    if (caption != captionKey_) {
        captionKey_ = caption;
        captionWidth_ = 0.0f;
        captionSinceMs_ = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now().time_since_epoch())
                              .count();
        if (!caption.empty() && dwrite_ && mediaTicker_) {
            ComPtr<IDWriteTextLayout> measure;
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(dwrite_->CreateTextLayout(caption.c_str(), static_cast<UINT32>(caption.size()),
                                                    mediaTicker_.Get(), 4000.0f, 40.0f,
                                                    measure.GetAddressOf())) &&
                SUCCEEDED(measure->GetMetrics(&metrics))) {
                captionWidth_ = metrics.width + 2.0f;
            }
        }
    }
    // The island may have appeared or gone from under the pointer.
    hoverPlay_ = false;
    hoverIdle_ = false;
    return true;
}

namespace {

long long SteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

} // namespace

bool Bar::SetNotice(const core::IslandNotice& notice) {
    if (notice.title.empty()) return false;
    const auto measure = [&](const std::wstring& s) {
        if (s.empty() || !dwrite_ || !mediaText_) return 0.0f;
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(dwrite_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), mediaText_.Get(), 4000.0f,
                                                40.0f, layout.GetAddressOf())) &&
            SUCCEEDED(layout->GetMetrics(&metrics))) {
            return metrics.width + 2.0f;
        }
        return 0.0f;
    };
    notice_ = notice;
    noticeTitleWidth_ = measure(notice.title);
    // The island holds the whole message when it can, and never less than its usual width.
    const float whole = noticeTitleWidth_ + (notice.detail.empty() ? 0.0f : 8.0f + measure(notice.detail));
    noticeAsk_ = std::clamp(whole, kCaptionAskDip, kNoticeMaxDip);
    noticeUntilMs_ = SteadyMs() + core::kIslandNoticeMs;
    hoverPlay_ = false;
    hoverIdle_ = false;
    return true;
}

bool Bar::ExpireNotice() {
    if (!NoticeUp() || SteadyMs() < noticeUntilMs_) return false;
    noticeUntilMs_ = 0;
    notice_ = {};
    noticeAsk_ = 0.0f;
    return true;
}

bool Bar::SetMicInUse(bool inUse, const std::wstring& app) {
    if (inUse == micInUse_ && app == micApp_) return false;
    micInUse_ = inUse;
    micApp_ = inUse ? app : std::wstring();
    if (!inUse) hoverMic_ = false;
    return true;
}

// Where the microphone dot sits: just right of the island, whichever form it takes.
D2D1_POINT_2F Bar::MicDotCentre(const ui::BarLayout& layout) const {
    const bool hasIsland = media_.active || ShowsTimer() || NoticeUp();
    const float edge = hasIsland ? layout.playPause.right : layout.idleIsland.right;
    return D2D1::Point2F(edge + kMicDotOffset, layout.midY);
}

bool Bar::OnMicDot(float xDip, float yDip) const {
    if (!micInUse_) return false;
    const ui::BarLayout layout = Layout();
    if (!layout.content.media) return false;
    const D2D1_POINT_2F c = MicDotCentre(layout);
    return std::fabs(xDip - c.x) <= kMicDotHit && std::fabs(yDip - c.y) <= kMicDotHit;
}

bool Bar::SetLyric(const LyricGlance& glance) {
    using namespace std::chrono;
    const long long now =
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    const long long elapsed = lyricAtMs_ == 0 ? 0 : (std::min)(now - lyricAtMs_, 100LL);
    lyricAtMs_ = now;

    bool changed = false;
    if (glance.text != lyric_) {
        lyric_ = glance.text;
        lyricTarget_ = 0.0f;
        if (!lyric_.empty() && dwrite_ && mediaText_) {
            ComPtr<IDWriteTextLayout> measure;
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(dwrite_->CreateTextLayout(lyric_.c_str(), static_cast<UINT32>(lyric_.size()),
                                                    mediaText_.Get(), 4000.0f, 40.0f,
                                                    measure.GetAddressOf())) &&
                SUCCEEDED(measure->GetMetrics(&metrics))) {
                lyricTarget_ = metrics.width + 4.0f;
            }
        }
        changed = true;
    }
    if (std::fabs(glance.progress - lyricProgress_) > 0.002f) {
        lyricProgress_ = glance.progress;
        changed = true;
    }

    // The island grows to the line and shrinks back to the title at a steady pace, a
    // little under a quarter of a second for a full line.
    const float step = static_cast<float>(elapsed) * kLyricGrowPerMs;
    const float from = lyricWidth_;
    if (lyricWidth_ < lyricTarget_) lyricWidth_ = (std::min)(lyricWidth_ + step, lyricTarget_);
    else lyricWidth_ = (std::max)(lyricWidth_ - step, lyricTarget_);
    if (lyric_.empty() && lyricWidth_ < kLyricMinGrow) lyricWidth_ = 0.0f;
    return changed || lyricWidth_ != from;
}

bool Bar::SetWeather(const core::Weather& weather) {
    if (weather == weather_) return false;
    weather_ = weather;
    RefreshIdle();
    return true;
}

void Bar::RefreshIdle() {
    idleText_ = core::IdleIslandText(idleDate_, weather_);
    idleWidth_ = 0.0f;
    if (idleText_.empty() || !dwrite_ || !ui_) return;
    ComPtr<IDWriteTextLayout> measure;
    if (SUCCEEDED(dwrite_->CreateTextLayout(idleText_.c_str(), static_cast<UINT32>(idleText_.size()),
                                            ui_.Get(), 1000.0f, 40.0f, measure.GetAddressOf()))) {
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(measure->GetMetrics(&metrics))) {
            idleWidth_ = std::ceil(metrics.widthIncludingTrailingWhitespace) + kIdlePadX * 2.0f;
        }
    }
}

bool Bar::SetTimer(const TimerGlance& glance) {
    if (glance == timer_) return false;
    const bool shownBefore = ShowsTimer();
    timer_ = glance;
    // The island may have changed hands under the pointer.
    if (shownBefore != ShowsTimer()) {
        hoverPlay_ = false;
        hoverIdle_ = false;
    }
    return true;
}

void Bar::SetMediaArt(std::vector<std::uint8_t> bgra, int px) {
    artPixels_ = std::move(bgra);
    artPx_ = px;
    artBitmap_.Reset();
}

bool Bar::SetLeftItems(bool appName, bool desktopDots) {
    if (appName == showAppName_ && desktopDots == showDesktopDots_) return false;
    showAppName_ = appName;
    showDesktopDots_ = desktopDots;
    return true;
}

bool Bar::SetDesktops(int count, int active) {
    count = std::clamp(count, 0, ui::kMaxDesktops);
    active = std::clamp(active, 0, (std::max)(count - 1, 0));
    if (count == desktops_ && active == activeDesktop_) return false;
    desktops_ = count;
    activeDesktop_ = active;
    return true;
}

ID2D1Bitmap* Bar::AvatarBitmap(ID2D1DeviceContext* context) {
    if (!avatarBitmap_ && !avatarPixels_.empty() && avatarPx_ > 0) {
        context->CreateBitmap(
            D2D1::SizeU(avatarPx_, avatarPx_), avatarPixels_.data(), avatarPx_ * 4,
            D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            avatarBitmap_.GetAddressOf());
    }
    return avatarBitmap_.Get();
}

ID2D1Bitmap* Bar::ArtBitmap(ID2D1DeviceContext* context) {
    if (!artBitmap_ && !artPixels_.empty() && artPx_ > 0) {
        context->CreateBitmap(
            D2D1::SizeU(artPx_, artPx_), artPixels_.data(), artPx_ * 4,
            D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            artBitmap_.GetAddressOf());
    }
    return artBitmap_.Get();
}

int Bar::IndexAt(float xDip, float yDip) const {
    const ui::BarLayout layout = Layout();
    return layout.systemIcons.IndexAt(D2D1::Point2F(xDip, yDip), kHitSize);
}

// The power button is not one of the system icons; its pointer target is a square
// centred on the glyph, like theirs.
static D2D1_RECT_F PowerHitRect(const ui::BarLayout& layout) {
    const float midX = (layout.power.left + layout.power.right) * 0.5f;
    const float midY = (layout.power.top + layout.power.bottom) * 0.5f;
    return D2D1::RectF(midX - kHitSize * 0.5f, midY - kHitSize * 0.5f, midX + kHitSize * 0.5f,
                       midY + kHitSize * 0.5f);
}

static bool InsideRect(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

// The tray slot under the point (an icon or the overflow button), or -1. Where a
// tray slot and a system icon overlap, the system icon keeps it.
int Bar::TraySlotAt(const ui::BarLayout& layout, float xDip, float yDip) const {
    if (layout.systemIcons.IndexAt(D2D1::Point2F(xDip, yDip), kHitSize) >= 0) return -1;
    return layout.trayIcons.IndexAt(D2D1::Point2F(xDip, yDip), kHitSize);
}

bool Bar::TipAt(float xDip, float yDip, std::wstring& text, D2D1_RECT_F& rect) const {
    const Slot slot = SlotAt(xDip, yDip);
    const ui::BarLayout layout = Layout();
    switch (slot) {
    case Slot::Power: text = Tr(L"Power"); rect = PowerHitRect(layout); return true;
    case Slot::Clock: text = Tr(L"Calendar"); rect = layout.clock; return true;
    case Slot::App: text = Tr(L"App menu"); rect = layout.appName; return true;
    case Slot::Avatar: text = Tr(L"Account"); rect = layout.avatar; return true;
    case Slot::Volume: text = Tr(L"Volume"); break;
    case Slot::Network: text = Tr(L"Network"); break;
    case Slot::Mic: text = Tr(L"Microphone"); break;
    case Slot::Bluetooth: text = Tr(L"Bluetooth"); break;
    case Slot::Settings: text = Tr(L"Control Center"); break;
    case Slot::Battery: text = Tr(L"Battery"); break;
    case Slot::Input: text = Tr(L"Keyboard layout"); break;
    case Slot::Picker: text = Tr(L"Color picker"); break;
    default: return false;
    }
    const int index = IndexAt(xDip, yDip);
    if (index < 0) return false;
    rect = layout.systemIcons.HitAt(index, kHitSize);
    return true;
}

bool Bar::OnMouseMove(float xDip, float yDip) {
    const ui::BarLayout layout = Layout();
    const int next = IndexAt(xDip, yDip);
    const int tray = TraySlotAt(layout, xDip, yDip);
    const bool power = InsideRect(PowerHitRect(layout), xDip, yDip);
    const int desktop = DesktopAt(xDip, yDip);
    const bool avatar = OnAvatar(xDip, yDip);
    const bool play = OnPlayPause(xDip, yDip);
    const bool idle = !media_.active && !ShowsTimer() && !NoticeUp() && InsideRect(IslandRect(layout), xDip, yDip);
    const bool mic = OnMicDot(xDip, yDip);
    if (play != hoverPlay_ || idle != hoverIdle_ || mic != hoverMic_) {
        hoverPlay_ = play;
        hoverIdle_ = idle;
        hoverMic_ = mic;
        hoverIndex_ = next;
        hoverTray_ = tray;
        hoverPower_ = power;
        hoverDesktop_ = desktop;
        hoverAvatar_ = avatar;
        return true;
    }
    if (next == hoverIndex_ && tray == hoverTray_ && power == hoverPower_ &&
        desktop == hoverDesktop_ && avatar == hoverAvatar_) {
        return false;
    }
    hoverAvatar_ = avatar;
    hoverIndex_ = next;
    hoverTray_ = tray;
    hoverPower_ = power;
    hoverDesktop_ = desktop;
    return true;
}

bool Bar::OnMouseLeave() {
    if (hoverIndex_ < 0 && hoverTray_ < 0 && !hoverPower_ && hoverDesktop_ < 0 && !hoverAvatar_ &&
        !hoverPlay_ && !hoverIdle_ && !hoverMic_) {
        return false;
    }
    hoverMic_ = false;
    hoverPlay_ = false;
    hoverIdle_ = false;
    hoverAvatar_ = false;
    hoverDesktop_ = -1;
    hoverIndex_ = -1;
    hoverTray_ = -1;
    hoverPower_ = false;
    return true;
}

bool Bar::SetTray(const std::vector<HICON>& icons, bool more, unsigned revision) {
    // A handle can be reused by a different icon, so a new revision drops every image.
    const bool changed = icons != trayIcons_ || more != trayMore_ || revision != trayRevision_;
    if (!changed) return false;
    if (revision != trayRevision_) trayImages_.Clear();
    trayRevision_ = revision;
    trayIcons_ = icons;
    trayMore_ = more;
    trayImages_.Retain(trayIcons_);
    // The pointer may now be over something else.
    hoverTray_ = -1;
    return true;
}

int Bar::DesktopAt(float xDip, float yDip) const {
    const ui::BarLayout layout = Layout();
    // Each dot is hit across half the gap on both sides, so the row has no dead spots.
    for (int i = 0; i < layout.desktopCount; ++i) {
        const D2D1_POINT_2F dot = layout.desktopDot[i];
        if (std::fabs(xDip - dot.x) <= ui::kDesktopHitHalf && yDip >= layout.pillTop &&
            yDip <= layout.pillBottom) {
            return i;
        }
    }
    return -1;
}

// The collapsed island as one target: from the cover to the play/pause button, for as
// long as something plays. Empty otherwise, so it hits nothing.
D2D1_RECT_F Bar::IslandRect(const ui::BarLayout& layout) const {
    if (!layout.content.media) return D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    if (!media_.active && !ShowsTimer() && !NoticeUp()) {
        return D2D1::RectF(layout.idleIsland.left, layout.pillTop, layout.idleIsland.right,
                           layout.pillBottom);
    }
    return D2D1::RectF(layout.albumArt.left, layout.pillTop, layout.playPause.right,
                       layout.pillBottom);
}

bool Bar::OnPlayPause(float xDip, float yDip) const {
    const ui::BarLayout layout = Layout();
    return layout.content.media && !NoticeUp() && (media_.active || ShowsTimer()) &&
           InsideRect(layout.playPause, xDip, yDip);
}

bool Bar::OnAvatar(float xDip, float yDip) const {
    return InsideRect(Layout().avatar, xDip, yDip);
}

int Bar::TrayIconAt(float xDip, float yDip) const {
    const ui::BarLayout layout = Layout();
    const int slot = TraySlotAt(layout, xDip, yDip);
    return slot >= 0 && slot < layout.trayShown ? slot : -1;
}

Bar::Slot Bar::SlotAt(float xDip, float yDip) const {
    if (InsideRect(PowerHitRect(Layout()), xDip, yDip)) return Slot::Power;
    const int index = IndexAt(xDip, yDip);
    const ui::BarLayout layout = Layout();
    if (InsideRect(layout.clock, xDip, yDip)) return Slot::Clock;
    if (InsideRect(layout.appName, xDip, yDip)) return Slot::App;
    if (InsideRect(layout.avatar, xDip, yDip)) return Slot::Avatar;
    if (InsideRect(IslandRect(layout), xDip, yDip)) return Slot::Island;
    if (index >= 0) {
        const int item = ItemAt(index, layout.systemIcons.count);
        for (const SlotIcon& icon : kSlotIcons) {
            if (icon.index == item) return icon.slot;
        }
    }
    if (layout.trayOverflow && TraySlotAt(layout, xDip, yDip) == layout.trayShown) {
        return Slot::Tray;
    }
    return Slot::None;
}

bool Bar::RefreshSystemState() {
    bool changed = false;
    if (audio_ && audio_->Poll()) changed = true;
    if (network_ && network_->Poll()) changed = true;
    return changed;
}

bool Bar::SetUnread(bool unread) {
    if (unread == unread_) return false;
    unread_ = unread;
    return true;
}

D2D1_RECT_F Bar::HitRectDip(Slot slot) const {
    const ui::BarLayout layout = Layout();
    if (slot == Slot::Power) return PowerHitRect(layout);
    if (slot == Slot::Clock) return layout.clock;
    if (slot == Slot::App) return layout.appName;
    if (slot == Slot::Avatar) return layout.avatar;
    if (slot == Slot::Island) return IslandRect(layout);
    if (slot == Slot::Tray) {
        if (!layout.trayOverflow) return D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
        return layout.trayIcons.HitAt(layout.trayShown, kHitSize);
    }
    for (const SlotIcon& icon : kSlotIcons) {
        if (icon.slot != slot) continue;
        const int position = PositionOf(icon.index, layout.systemIcons.count);
        if (position >= 0) return layout.systemIcons.HitAt(position, kHitSize);
    }
    return D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
}

bool Bar::Tick() {
    SYSTEMTIME now{};
    GetLocalTime(&now);

    wchar_t time[64] = L"";
    wchar_t date[64] = L"";
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &now, nullptr, time, 64);
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &now, L"ddd, MM/dd", date, 64, nullptr);

    wchar_t full[128] = L"";
    swprintf_s(full, L"%s  \u00B7  %s", time, date);

    // The idle island's date: "Thu 26 Nov", in the user's own order and language.
    wchar_t day[64] = L"";
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &now, L"ddd d MMM", day, 64, nullptr);

    const bool clockSame = wcscmp(full, clockFull_) == 0 && wcscmp(time, clockShort_) == 0;
    const bool daySame = wcscmp(day, idleDate_) == 0;
    if (clockSame && daySame) return false;

    wcscpy_s(clockFull_, full);
    wcscpy_s(clockShort_, time);
    if (!daySame) {
        wcscpy_s(idleDate_, day);
        RefreshIdle();
    }
    return true;
}

bool Bar::Paint(gfx::Device& device, gfx::Surface& surface) {
    return surface.Draw(device, [&](ID2D1DeviceContext* context, float width, float height) {
        widthDip_ = width;
        heightDip_ = height;

        const ui::BarLayout layout = Layout();

        ComPtr<ID2D1SolidColorBrush> background, border, group, hover, accent, accentSoft, text,
            dim, danger;
        context->CreateSolidColorBrush(th::BarBg, background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::GroupBg, group.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hover.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::AccentSoft, accentSoft.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Danger, danger.GetAddressOf());

        // Floating container.
        const auto barShape = ui::RoundedRect(layout.bar, th::BarRadius);
        ui::FillPill(context, background.Get(), barShape);
        ui::StrokePill(context, border.Get(), barShape, 1.0f);

        // Left cluster.
        ui::FillPill(context, group.Get(), ui::RoundedRect(layout.leftPill, th::GroupRadius));

        // Avatar: the account picture in a circle, or the initials on a soft disc.
        {
            const D2D1_RECT_F box = layout.avatar;
            const float size = box.right - box.left;
            const D2D1_ELLIPSE disc = D2D1::Ellipse(
                D2D1::Point2F((box.left + box.right) * 0.5f, (box.top + box.bottom) * 0.5f),
                size * 0.5f, size * 0.5f);
            if (hoverAvatar_) {
                context->FillEllipse(D2D1::Ellipse(disc.point, size * 0.5f + 3.0f, size * 0.5f + 3.0f),
                                     hover.Get());
            }
            if (ID2D1Bitmap* picture = AvatarBitmap(context)) {
                ui::FillEllipseWithBitmap(context, picture, disc);
            } else {
                context->FillEllipse(disc, accentSoft.Get());
                context->DrawText(initials_.c_str(), static_cast<UINT32>(initials_.size()),
                                  initialsFormat_.Get(), box, text.Get(),
                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }

        if (layout.appName.right > layout.appName.left) {
            context->DrawText(appName_.c_str(), static_cast<UINT32>(appName_.size()), ui_.Get(),
                              layout.appName, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }

        for (int i = 0; i < layout.desktopCount; ++i) {
            if (i == hoverDesktop_) {
                ui::DrawDot(context, hover.Get(), layout.desktopDot[i], ui::kDesktopDotRadiusHover);
            }
            ui::DrawDot(context, i == activeDesktop_ ? accent.Get() : dim.Get(),
                        layout.desktopDot[i], i == activeDesktop_ ? 4.5f : 3.5f);
        }

        // Right cluster: clock, system pill, power.
        ui::FillPill(context, group.Get(), ui::RoundedRect(layout.systemPill, th::GroupRadius));

        if (hoverIndex_ >= 0 && hoverIndex_ < layout.systemIcons.count) {
            const D2D1_RECT_F hit = layout.systemIcons.HitAt(hoverIndex_, kHitSize);
            ui::FillPill(context, hover.Get(), ui::RoundedRect(hit, kHoverRadius));
        }

        // The tray: apps' icons in one ink, then the button that lists them all.
        if (hoverTray_ >= 0 && hoverTray_ < layout.trayIcons.count) {
            const D2D1_RECT_F hit = layout.trayIcons.HitAt(hoverTray_, kHitSize);
            ui::FillPill(context, hover.Get(), ui::RoundedRect(hit, kHoverRadius));
        }
        for (int i = 0; i < layout.trayShown && i < static_cast<int>(trayIcons_.size()); ++i) {
            if (ID2D1Bitmap* bitmap = trayImages_.Get(context, trayIcons_[static_cast<size_t>(i)])) {
                context->DrawBitmap(bitmap, layout.trayIcons.At(i), 1.0f,
                                    D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            }
        }
        if (layout.trayOverflow) {
            ui::DrawGlyph(context, th::glyph::More, icons_.Get(),
                          hoverTray_ == layout.trayShown ? text.Get() : dim.Get(),
                          layout.trayIcons.At(layout.trayShown));
        }

        const bool muted = audio_ && audio_->Muted();
        const bool micMuted = audio_ && audio_->MicMuted();
        // The mute glyph means silence, so a real zero level uses it too.
        const bool silent = muted || (audio_ && audio_->Level() < kSilentLevel);
        for (int i = 0; i < layout.systemIcons.count && i < kSystemGlyphCount; ++i) {
            const int item = ItemAt(i, layout.systemIcons.count);
            const wchar_t* glyph = kSystemGlyphs[item];
            if (item == kVolumeIndex && silent) glyph = th::glyph::Mute;
            if (item == kNetworkIndex && network_) glyph = NetworkGlyph(network_->State());

            // Volume and microphone carry their state in colour; the rest stay neutral.
            ID2D1Brush* brush = text.Get();
            if (item == kVolumeIndex) brush = silent ? danger.Get() : text.Get();
            else if (item == kMicIndex) brush = micMuted ? danger.Get() : text.Get();

            const D2D1_RECT_F slot = layout.systemIcons.At(i);
            if (item == kBatteryIndex) {
                // Icon on the left of the widened slot, the percentage after it.
                const core::BatteryState state = core::BatteryForDisplay(
                    battery_ ? battery_->State() : core::BatteryState{});
                const float cy = (slot.top + slot.bottom) * 0.5f;
                ID2D1Brush* ink = state.Low() ? danger.Get() : text.Get();
                ui::DrawBatteryIcon(context,
                                    D2D1::RectF(slot.left, cy - kBatteryHeight * 0.5f,
                                                slot.left + kBatteryWidth, cy + kBatteryHeight * 0.5f),
                                    state, text.Get(), text.Get(), danger.Get(), group.Get());
                const std::wstring percent = core::BatteryTitle(state);
                context->DrawText(percent.c_str(), static_cast<UINT32>(percent.size()), ui_.Get(),
                                  D2D1::RectF(slot.left + kBatteryWidth + kBatteryTextGap,
                                              slot.top, slot.right, slot.bottom),
                                  ink, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                continue;
            }
            ui::DrawGlyph(context, glyph, icons_.Get(), brush, slot);

            // A muted microphone keeps its own glyph and gets a slash, so it never
            // reads as "sound off".
            if (item == kMicIndex && micMuted) {
                ui::DrawSlash(context, danger.Get(), slot, kMicSlashWidth, kMicSlashInset);
            }

            // Something waits in the notification history. Accent, not danger: it
            // is news, not a fault.
            if (item == kSettingsIndex && unread_) {
                ui::DrawDot(context, accent.Get(),
                            D2D1::Point2F(slot.right - kStateDotRadius, slot.top + kStateDotRadius),
                            kStateDotRadius);
            }

            // Linked but no internet: same glyph plus a problem marker, so the
            // state stays readable at a glance.
            if (item == kNetworkIndex && network_ &&
                network_->State() == core::LinkState::NoInternet) {
                ui::DrawDot(context, danger.Get(),
                            D2D1::Point2F(slot.right - kStateDotRadius, slot.top + kStateDotRadius),
                            kStateDotRadius);
            }
        }
        if (hoverPower_) {
            ui::FillPill(context, hover.Get(), ui::RoundedRect(PowerHitRect(layout), kHoverRadius));
        }
        ui::DrawGlyph(context, th::glyph::Power, icons_.Get(), hoverPower_ ? text.Get() : dim.Get(),
                      layout.power);
        ui::DrawGlyph(context, layout.content.clockDate ? clockFull_ : clockShort_, clock_.Get(),
                      text.Get(), layout.clock);

        // Center, nothing playing: the date and weather, which open the island.
        if (layout.content.media && !media_.active && !ShowsTimer() && !NoticeUp()) {
            const D2D1_RECT_F pill = layout.idleIsland;
            if (hoverIdle_) {
                ui::FillPill(context, hover.Get(),
                             ui::RoundedRect(pill, (pill.bottom - pill.top) * 0.5f));
            }
            context->DrawText(idleText_.c_str(), static_cast<UINT32>(idleText_.size()), ui_.Get(),
                              D2D1::RectF(pill.left + kIdlePadX, pill.top, pill.right - kIdlePadX,
                                          pill.bottom),
                              hoverIdle_ ? text.Get() : dim.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }

        // Karaoke: the line dim, then again in the accent up to what has been sung, shrunk a
        // little if the room cannot hold it yet.
        const auto drawLyric = [&](const D2D1_RECT_F& box) {
            const float room = box.right - box.left;
            const float full = (std::max)(lyricTarget_ - 4.0f, 1.0f);
            const float scale = full > room ? (std::max)(0.7f, room / full) : 1.0f;
            const float lineW = (std::min)(full, room / scale);
            const float left = box.left + (room - lineW * scale) * 0.5f;
            D2D1_MATRIX_3X2_F base;
            context->GetTransform(&base);
            context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(left, layout.midY)) * base);
            const D2D1_RECT_F line = D2D1::RectF(left, box.top, left + lineW + 4.0f, box.bottom);
            text->SetOpacity(0.5f);
            context->DrawText(lyric_.c_str(), static_cast<UINT32>(lyric_.size()), mediaText_.Get(),
                              line, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            text->SetOpacity(1.0f);
            context->PushAxisAlignedClip(
                D2D1::RectF(left - 1.0f, box.top, left + lineW * lyricProgress_, box.bottom),
                D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            context->DrawText(lyric_.c_str(), static_cast<UINT32>(lyric_.size()), mediaText_.Get(),
                              line, accent.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            context->PopAxisAlignedClip();
            context->SetTransform(base);
        };

        // Center: the foremost timer, when it has the island.
        if (layout.content.media && ShowsTimer() && !NoticeUp()) {
            const D2D1_RECT_F ringBox = layout.albumArt;
            const D2D1_POINT_2F centre = D2D1::Point2F((ringBox.left + ringBox.right) * 0.5f, layout.midY);
            const float radius = (ringBox.right - ringBox.left) * 0.5f - 1.5f;
            ID2D1Brush* tone = timer_.ringing ? danger.Get() : (timer_.paused ? dim.Get() : accent.Get());
            context->DrawEllipse(D2D1::Ellipse(centre, radius, radius), hover.Get(), 2.0f);
            ui::DrawRing(context, nullptr, centre, radius, timer_.ringing ? 1.0f : timer_.fraction,
                         tone, 2.0f);

            if (!timer_.ringing && !lyric_.empty()) {
                // The time left, small, and the karaoke beside it. A ringing timer keeps the
                // whole island: it is the one thing that must not be missed.
                D2D1_RECT_F timeBox = layout.mediaText;
                timeBox.right = timeBox.left + TimerChipDip() - 8.0f;
                context->DrawText(timer_.time.c_str(), static_cast<UINT32>(timer_.time.size()),
                                  mediaText_.Get(), timeBox, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                D2D1_RECT_F lyricBox = layout.mediaText;
                lyricBox.left += TimerChipDip();
                drawLyric(lyricBox);
            } else {
                // The time in a box of its own, so a long one is never cut, and the label
                // (and "+N" when others ring too) in what is left.
                const bool lit = timer_.ringing && timer_.flash;
                ID2D1Brush* tone2 = timer_.ringing ? (lit ? text.Get() : danger.Get()) : text.Get();
                D2D1_RECT_F timeBox = layout.mediaText;
                timeBox.right = timeBox.left + TimerChipDip() - 8.0f;
                context->DrawText(timer_.time.c_str(), static_cast<UINT32>(timer_.time.size()),
                                  mediaText_.Get(), timeBox, tone2, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                const std::wstring extra = TimerExtra();
                if (!extra.empty()) {
                    D2D1_RECT_F labelBox = layout.mediaText;
                    labelBox.left += TimerChipDip();
                    context->DrawText(extra.c_str(), static_cast<UINT32>(extra.size()), mediaText_.Get(),
                                      labelBox, tone2, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }

            // A dot says the music is playing behind it.
            if (media_.active && media_.playing) {
                ui::DrawDot(context, dim.Get(),
                            D2D1::Point2F((layout.sourceDots.left + layout.sourceDots.right) * 0.5f, layout.midY),
                            kSourceDotRadius);
            }

            if (hoverPlay_) {
                ui::DrawDot(context, hover.Get(),
                            D2D1::Point2F((layout.playPause.left + layout.playPause.right) * 0.5f, layout.midY),
                            (layout.playPause.right - layout.playPause.left) * 0.5f);
            }
            ui::DrawGlyph(context,
                          timer_.ringing ? th::glyph::Check : (timer_.paused ? th::glyph::Play : th::glyph::Pause),
                          icons_.Get(), hoverPlay_ ? text.Get() : dim.Get(), layout.playPause);
        }

        // Center: the collapsed island, only while something has a media session.
        // A notice (a device connected, something copied) takes the island's place for a moment.
        if (layout.content.media && NoticeUp()) {
            const D2D1_RECT_F art = layout.albumArt;
            context->FillRoundedRectangle(ui::RoundedRect(art, 4.0f), accentSoft.Get());
            ui::DrawGlyph(context, notice_.glyph.c_str(), icons_.Get(), accent.Get(), art);
            const D2D1_RECT_F box = layout.mediaText;
            D2D1_RECT_F titleBox = box;
            titleBox.right = (std::min)(box.right, box.left + noticeTitleWidth_ + 2.0f);
            context->DrawText(notice_.title.c_str(), static_cast<UINT32>(notice_.title.size()),
                              mediaText_.Get(), titleBox, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            D2D1_RECT_F detailBox = box;
            detailBox.left = titleBox.right + 8.0f;
            if (detailBox.left < detailBox.right && !notice_.detail.empty()) {
                context->DrawText(notice_.detail.c_str(), static_cast<UINT32>(notice_.detail.size()),
                                  mediaText_.Get(), detailBox, dim.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }

        if (layout.content.media && media_.active && !ShowsTimer() && !NoticeUp()) {
            const D2D1_RECT_F art = layout.albumArt;
            const D2D1_ROUNDED_RECT artShape = ui::RoundedRect(art, 4.0f);
            ID2D1Bitmap* cover = ArtBitmap(context);
            ComPtr<ID2D1BitmapBrush> coverBrush;
            if (cover && SUCCEEDED(context->CreateBitmapBrush(cover, coverBrush.GetAddressOf()))) {
                const float scale = (art.right - art.left) / static_cast<float>(artPx_);
                coverBrush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                coverBrush->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                                         D2D1::Matrix3x2F::Translation(art.left, art.top));
                context->FillRoundedRectangle(artShape, coverBrush.Get());
            } else {
                // No cover: a plain soft tile.
                context->FillRoundedRectangle(artShape, accentSoft.Get());
            }

            // A timer that is not the one with the island still shows: a small ring with its
            // progress and the time left, before the text.
            D2D1_RECT_F textBox = layout.mediaText;
            if (HasTimerChip()) {
                const D2D1_POINT_2F ring = D2D1::Point2F(textBox.left + 6.0f, layout.midY);
                ID2D1Brush* tone = timer_.paused ? dim.Get() : accent.Get();
                context->DrawEllipse(D2D1::Ellipse(ring, 5.5f, 5.5f), hover.Get(), 1.5f);
                ui::DrawRing(context, nullptr, ring, 5.5f, timer_.fraction, tone, 1.5f);
                D2D1_RECT_F timeBox = textBox;
                timeBox.left += 16.0f;
                timeBox.right = textBox.left + TimerChipDip() - 6.0f;
                context->DrawText(timer_.time.c_str(), static_cast<UINT32>(timer_.time.size()),
                                  mediaText_.Get(), timeBox, timer_.paused ? dim.Get() : text.Get(),
                                  D2D1_DRAW_TEXT_OPTIONS_CLIP);
                textBox.left += TimerChipDip();
            }
            if (!lyric_.empty()) {
                drawLyric(textBox);
            } else {
                const std::wstring caption = core::MediaCaption(media_);
                const float boxWidth = textBox.right - textBox.left;
                if (captionWidth_ > boxWidth) {
                    // Too long for its room: a ticker, faded at both ends of the box.
                    const long long now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                              std::chrono::steady_clock::now().time_since_epoch())
                                              .count();
                    const float offset =
                        core::MarqueeOffset(now - captionSinceMs_, captionWidth_, boxWidth);
                    const float repeat = core::MarqueePeriodDip(captionWidth_);
                    const float fade = (std::min)(kMarqueeFadeDip, boxWidth * 0.25f) / boxWidth;
                    // The left end fades only once the line has moved off it: at rest the
                    // first letter is whole.
                    const float leftAlpha = 1.0f - (std::min)(offset / kMarqueeFadeDip, 1.0f);
                    const D2D1_GRADIENT_STOP stops[4] = {{0.0f, D2D1::ColorF(0, leftAlpha)},
                                                         {fade, D2D1::ColorF(0, 1.0f)},
                                                         {1.0f - fade, D2D1::ColorF(0, 1.0f)},
                                                         {1.0f, D2D1::ColorF(0, 0.0f)}};
                    ComPtr<ID2D1GradientStopCollection> collection;
                    ComPtr<ID2D1LinearGradientBrush> mask;
                    const bool masked =
                        SUCCEEDED(context->CreateGradientStopCollection(stops, 4, collection.GetAddressOf())) &&
                        SUCCEEDED(context->CreateLinearGradientBrush(
                            D2D1::LinearGradientBrushProperties(D2D1::Point2F(textBox.left, 0.0f),
                                                                D2D1::Point2F(textBox.right, 0.0f)),
                            collection.Get(), mask.GetAddressOf()));
                    if (masked) {
                        context->PushLayer(D2D1::LayerParameters1(textBox, nullptr,
                                                                  D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                                  D2D1::IdentityMatrix(), 1.0f, mask.Get(),
                                                                  D2D1_LAYER_OPTIONS1_NONE),
                                           nullptr);
                    } else {
                        context->PushAxisAlignedClip(textBox, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                    }
                    for (int copy = 0; copy < 2; ++copy) {
                        const float left = textBox.left - offset + repeat * static_cast<float>(copy);
                        context->DrawText(caption.c_str(), static_cast<UINT32>(caption.size()),
                                          mediaTicker_.Get(),
                                          D2D1::RectF(left, textBox.top, left + captionWidth_ + 4.0f,
                                                      textBox.bottom),
                                          text.Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
                    }
                    if (masked) context->PopLayer();
                    else context->PopAxisAlignedClip();
                } else {
                    context->DrawText(caption.c_str(), static_cast<UINT32>(caption.size()), mediaText_.Get(),
                                      textBox, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }

            // One dot per app with a session, the followed one in the accent colour.
            const int sourceDots = media_.sources >= 2 ? (std::min)(media_.sources, ui::kMaxMediaChips) : 0;
            if (sourceDots > 0) {
                const int shown = sourceDots;
                const float cx = (layout.sourceDots.left + layout.sourceDots.right) * 0.5f;
                const float top = layout.midY - kSourceDotStep * static_cast<float>(shown - 1) * 0.5f;
                for (int i = 0; i < shown; ++i) {
                    ui::DrawDot(context, (i < sourceDots && i == media_.selected) ? accent.Get() : dim.Get(),
                                D2D1::Point2F(cx, top + kSourceDotStep * static_cast<float>(i)),
                                kSourceDotRadius);
                }
            }

            if (hoverPlay_) {
                ui::DrawDot(context, hover.Get(),
                            D2D1::Point2F((layout.playPause.left + layout.playPause.right) * 0.5f,
                                          layout.midY),
                            (layout.playPause.right - layout.playPause.left) * 0.5f);
            }
            ui::DrawGlyph(context, media_.playing ? th::glyph::Pause : th::glyph::Play,
                          icons_.Get(), hoverPlay_ ? text.Get() : dim.Get(), layout.playPause);
        }

        // The microphone is in use: a yellow dot just right of the island, whichever form
        // it takes. It sits in the gap before the clock, which is 8 DIP at least.
        if (micInUse_ && layout.content.media) {
            const D2D1_POINT_2F dot = MicDotCentre(layout);
            ComPtr<ID2D1SolidColorBrush> amber;
            context->CreateSolidColorBrush(th::MicDot, amber.GetAddressOf());
            if (amber) ui::DrawDot(context, amber.Get(), dot, kMicDotRadius);
            // Hovering the dot names the app that has the microphone.
            if (hoverMic_) {
                const std::wstring sentence = core::MicUsageText(micApp_);
                const float left = dot.x + kMicDotRadius + 6.0f;
                const float right = (std::min)(left + 300.0f, layout.clock.left - 6.0f);
                if (right > left + 16.0f) {
                    const float top = layout.pillTop;
                    const float bottom = layout.midY + (layout.midY - layout.pillTop);
                    context->DrawText(sentence.c_str(), static_cast<UINT32>(sentence.size()), ui_.Get(),
                                      D2D1::RectF(left, top, right, bottom), text.Get(),
                                      D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }
        }
    });
}

} // namespace bruma::shell

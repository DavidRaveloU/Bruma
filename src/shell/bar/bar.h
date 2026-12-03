#pragma once
#include <d2d1.h>
#include <dwrite.h>
#include <windows.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/island_notice.h"
#include "core/media.h"
#include "core/system_icons.h"
#include "core/weather.h"
#include "gfx/surface.h"
#include "platform/audio.h"
#include "platform/battery.h"
#include "platform/network.h"
#include "shell/slot.h"
#include "shell/tray_images.h"
#include "ui/layout.h"

namespace bruma::shell {

// The floating top bar. Owns its text formats, the cached clock strings and
// the pointer state; all geometry comes from ui::ComputeBarLayout.
class Bar {
public:
    using Slot = shell::Slot;

    bool Init(gfx::Device& device, platform::Audio& audio, platform::Network& network);
    // The battery the last system icon shows; without one it stays a plain bolt.
    void SetBattery(const platform::Battery* battery) { battery_ = battery; }
    bool Paint(gfx::Device& device, gfx::Surface& surface);

    // Updates the clock; returns true when any rendered text changed.
    bool Tick();

    // Pointer input, in DIPs. Each returns true when something must be repainted.
    bool OnMouseMove(float xDip, float yDip);
    bool OnMouseLeave();

    // Which panel slot, if any, the point falls on. In DIPs.
    Slot SlotAt(float xDip, float yDip) const;

    // The name of the control under the point and its rectangle (DIPs), for a tooltip. False over
    // anything with no name worth showing (the island, an app's tray icon, empty bar).
    bool TipAt(float xDip, float yDip, std::wstring& text, D2D1_RECT_F& rect) const;

    // Re-reads the system state (volume and capture mute). Returns true when the
    // visible state changed.
    bool RefreshSystemState();

    // The left pill. The focused app's name (empty hides it); the signed-in user's
    // name, whose initials stand in until a picture arrives; that picture
    // (premultiplied BGRA, `px` x `px`); and the virtual desktops (how many, which
    // one is active; zero hides the dots). Each returns true when the bar changed.
    bool SetAppName(const std::wstring& name);
    bool SetAccountName(const std::wstring& name);
    void SetAvatar(std::vector<std::uint8_t> bgra, int px);
    bool SetDesktops(int count, int active);
    // What the left pill shows besides the avatar (the settings); true when the layout changed.
    bool SetLeftItems(bool appName, bool desktopDots);
    // The right pill: which icons, in which order, and the gap between them (the settings).
    bool SetSystemIcons(const std::vector<int>& icons, float gap);
    // The island as a whole (the settings): off, the centre of the bar stays empty and notices are dropped.
    bool SetIslandEnabled(bool enabled);
    void SetNoticeSeconds(int seconds);
    int ActiveDesktop() const { return activeDesktop_; }
    // Which desktop dot lies under the point, or -1.
    int DesktopAt(float xDip, float yDip) const;
    // Whether the point is on the account avatar.
    bool OnAvatar(float xDip, float yDip) const;

    // The collapsed island: what is playing (nothing playing hides it) and its cover
    // (premultiplied BGRA, `px` x `px`; empty clears it). SetMedia returns true when
    // the bar changed.
    bool SetMedia(const core::MediaState& state);
    // The line of lyrics being sung and how much of it has been sung (0 to 1). While
    // there is one, the collapsed island widens to hold it whole and shows it as karaoke
    // in place of the title; with an empty line it goes back to the title. Returns true
    // when the bar changed.
    struct LyricGlance {
        std::wstring text;
        float progress = 0.0f;
    };
    bool SetLyric(const LyricGlance& glance);
    // Whether an app is using the microphone: a small yellow dot beside the collapsed
    // island. Returns true when the bar changed.
    bool SetMicInUse(bool inUse, const std::wstring& app = {});
    // Whether the lyric still changes what the bar draws (a line on show, or the island
    // still settling back), so the caller keeps feeding it at frame rate.
    bool LyricActive() const { return !lyric_.empty() || lyricWidth_ > 0.0f; }
    // Whether the title is scrolling like a ticker because it does not fit its room, which
    // needs a frame timer of its own.
    bool MarqueeActive() const;
    // The foremost timer, for the same collapsed island. It takes the island's place
    // when it rings, or when its widget saw activity more recently than the music
    // (`preferred`), or when nothing plays. Returns true when the bar changed.
    struct TimerGlance {
        bool active = false;
        bool preferred = false;
        bool ringing = false;
        bool paused = false;
        bool flash = false; // the ringing flash, on for this half second
        float fraction = 0.0f;
        std::wstring time;  // "4:32"
        std::wstring label;
        int moreRinging = 0; // other timers ringing besides this one
        bool operator==(const TimerGlance&) const = default;
    };
    bool SetTimer(const TimerGlance& glance);
    // The weather the idle island shows beside the date; an invalid one leaves the date
    // alone. Returns true when the bar changed.
    bool SetWeather(const core::Weather& weather);
    // Whether the collapsed island shows the timer rather than the music; then its
    // button pauses / resumes (or stops) the timer.
    bool NoticeUp() const { return noticeUntilMs_ > 0; }
    bool ShowsTimer() const {
        return timer_.active && (timer_.ringing || timer_.preferred || !media_.active);
    }
    void SetMediaArt(std::vector<std::uint8_t> bgra, int px);
    // A short message that takes the collapsed island's place for core::kIslandNoticeMs: a
    // device connected, something copied. A newer one replaces it. Returns true when the bar
    // changed.
    bool SetNotice(const core::IslandNotice& notice);
    // Takes the notice down when its time is up. Returns true when the bar changed.
    bool ExpireNotice();
    // Whether the point is on the island's play/pause button.
    bool OnPlayPause(float xDip, float yDip) const;

    // Whether the notification history holds anything; shown as a dot on the
    // Control Center icon. Returns true when that changed.
    bool SetUnread(bool unread);

    // A slot's pointer target in DIPs, which its panel uses to centre itself under
    // the icon. Empty when the slot is not on the bar at this width.
    D2D1_RECT_F HitRectDip(Slot slot) const;

    // The tray icons to show, left to right (the app's icon handles, which stay
    // valid while the tray keeps them), and whether the overflow button must be
    // there because some icons are kept off the bar. `revision` changes whenever
    // any icon's picture may have. Returns true when that changed.
    bool SetTray(const std::vector<HICON>& icons, bool more, unsigned revision);

    // Which of the icons given to SetTray lies under the point, or -1. Icons that
    // did not fit are not on the bar, so they are never hit.
    int TrayIconAt(float xDip, float yDip) const;

private:
    int TraySlotAt(const ui::BarLayout& layout, float xDip, float yDip) const;

    ui::BarLayout Layout() const;
    // Rebuilds the idle island's text and the width it asks the layout for.
    void RefreshIdle();
    D2D1_RECT_F IslandRect(const ui::BarLayout& layout) const;
    ID2D1Bitmap* AvatarBitmap(ID2D1DeviceContext* context);
    ID2D1Bitmap* ArtBitmap(ID2D1DeviceContext* context);
    int IndexAt(float xDip, float yDip) const;

    platform::Audio* audio_ = nullptr;
    platform::Network* network_ = nullptr;
    const platform::Battery* battery_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> ui_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> clock_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> initialsFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> mediaText_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> mediaTicker_; // the same, never trimmed

    std::wstring appName_;
    float appNameWidth_ = 0.0f;
    std::wstring initials_ = L"?";
    std::vector<std::uint8_t> avatarPixels_;
    int avatarPx_ = 0;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> avatarBitmap_;
    core::MediaState media_;
    bool micInUse_ = false;
    bool hoverMic_ = false;
    std::wstring micApp_;
    bool OnMicDot(float xDip, float yDip) const;
    D2D1_POINT_2F MicDotCentre(const ui::BarLayout& layout) const;
    std::wstring lyric_;
    float lyricProgress_ = 0.0f;
    float lyricTarget_ = 0.0f; // the text width asked of the island for this line
    float lyricWidth_ = 0.0f;  // what it has grown to so far; 0 when back to the title
    long long lyricAtMs_ = 0;
    TimerGlance timer_;
    core::IslandNotice notice_;
    long long noticeUntilMs_ = 0; // steady-clock ms when it comes down; 0 when none
    float noticeTitleWidth_ = 0.0f;
    float noticeAsk_ = 0.0f;
    // Whether the music has the island with a timer behind it, which then shows as a chip.
    bool HasTimerChip() const { return media_.active && timer_.active && !ShowsTimer(); }
    float MediaTextAsk() const;
    float TimerChipDip() const;
    // Where the title is drawn: the island text, after the timer chip when there is one.
    D2D1_RECT_F CaptionBox(const ui::BarLayout& layout) const;
    float captionWidth_ = 0.0f;       // the title as drawn, in DIP
    long long captionSinceMs_ = 0;    // when it began to show, for the ticker
    std::wstring captionKey_;
    std::wstring TimerExtra() const;
    std::vector<std::uint8_t> artPixels_;
    int artPx_ = 0;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> artBitmap_;
    bool hoverPlay_ = false;
    bool hoverIdle_ = false;
    core::Weather weather_;
    wchar_t idleDate_[64] = L"";
    std::wstring idleText_; // what the idle island says: the date, then the weather
    float idleWidth_ = 0.0f;
    int desktops_ = 0;
    std::vector<int> wantedIcons_ = core::ParseSystemIcons(core::DefaultSystemIcons());
    float iconGap_ = 8.0f;
    bool islandOn_ = true;
    long long noticeMs_ = core::kIslandNoticeMs;
    core::SystemIconPlan IconPlan() const;
    ui::SystemSpec SystemSpecNow() const;
    bool showAppName_ = true;
    bool showDesktopDots_ = true;
    int activeDesktop_ = 0;

    wchar_t clockFull_[128] = L"";
    wchar_t clockShort_[64] = L"";

    float widthDip_ = 0.0f;
    float heightDip_ = 0.0f;
    int hoverIndex_ = -1;
    int hoverTray_ = -1;
    int hoverDesktop_ = -1;
    bool hoverAvatar_ = false;
    bool hoverPower_ = false;

    std::vector<HICON> trayIcons_;
    bool trayMore_ = false;
    unsigned trayRevision_ = 0;
    TrayImages trayImages_;
    bool unread_ = false;
};

} // namespace bruma::shell

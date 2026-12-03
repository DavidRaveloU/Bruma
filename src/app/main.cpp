#include <windows.h>
#include <dwmapi.h>
#include <dbt.h>
#include <mmsystem.h>

#include <algorithm>
#include <map>
#include <optional>
#include <cstdlib>
#include <string>
#include <thread>
#include <shellapi.h>

#include "core/i18n.h"
#include "core/log.h"
#include "core/paths.h"
#include "core/tour.h"
#include "core/system_icons.h"
#include "core/theme_mode.h"
#include "platform/appearance.h"
#include "core/tray_choice.h"
#include "gfx/device.h"
#include "platform/appbar.h"
#include "platform/work_area.h"
#include "platform/audio.h"
#include "platform/battery.h"
#include "platform/desktops.h"
#include "platform/foreground_app.h"
#include "core/clipboard_history.h"
#include "core/island_notice.h"
#include "platform/clipboard.h"
#include "platform/media.h"
#include "platform/user_account.h"
#include "platform/bluetooth.h"
#include "platform/display.h"
#include "platform/folder_verb.h"
#include "core/folder_verb.h"
#include "shell/popup_menu.h"
#include "platform/network.h"
#include "platform/notifications.h"
#include "platform/radio.h"
#include "shell/bar/bar.h"
#include "core/explorer_choose.h"
#include "platform/dialog_hook.h"
#include "platform/folder_handoff.h"
#include "platform/text_file.h"
#include "shell/tooltip.h"
#include "shell/battery_panel.h"
#include "shell/account_panel.h"
#include "shell/clipboard_page.h"
#include "shell/wallpaper_page.h"
#include "shell/timer_page.h"
#include "platform/lyrics.h"
#include "platform/image_output.h"
#include "core/lyrics.h"
#include "platform/mic_privacy.h"
#include "shell/weather_page.h"
#include "platform/timers.h"
#include "platform/weather.h"
#include "platform/wallpaper.h"
#include "platform/audio_spectrum.h"
#include "platform/guard_launch.h"
#include "platform/windows_taskbar.h"
#include "core/chord_text.h"
#include "platform/hotkeys.h"
#include "platform/spotify.h"
#include "shell/island_panel.h"
#include "shell/media_page.h"
#include "shell/app_menu_panel.h"
#include "shell/calendar_panel.h"
#include "shell/bluetooth_panel.h"
#include "platform/app_launch.h"
#include "platform/brightness.h"
#include "platform/settings_store.h"
#include "platform/ui_language.h"
#include "platform/toast_suppressor.h"
#include "platform/tray.h"
#include "platform/report.h"
#include "platform/startup_task.h"
#include "platform/update_check.h"
#include "shell/control_center.h"
#include "shell/toast_banner.h"
#include "shell/network_panel.h"
#include "shell/panel_host.h"
#include "shell/input_panel.h"
#include "shell/color_picker.h"
#include "shell/snip_tool.h"
#include "shell/dock.h"
#include "shell/explorer.h"
#include "shell/settings_window.h"
#include "shell/tour_window.h"
#include "shell/spotlight.h"
#include "shell/power_panel.h"
#include "shell/tray_panel.h"
#include "shell/volume_popover.h"
#include "ui/theme.h"

namespace {

using bruma::core::i18n::Format;
using bruma::core::i18n::Tr;

bruma::gfx::Device gDevice;
bruma::gfx::Surface gSurface;
bruma::shell::Bar gBar;
bruma::shell::VolumePopover gVolumePopover;
bruma::shell::NetworkPanel gNetworkPanel;
bruma::shell::BluetoothPanel gBluetoothPanel;
bruma::shell::ControlCenter gControlCenter;
bruma::shell::ToastBanner gToast;
bruma::shell::Tooltip gBarTip;
bruma::platform::ToastSuppressor gToastSuppressor;
bruma::platform::WindowsTaskbar gWindowsTaskbar;
bruma::shell::Dock gDock;
bruma::shell::PanelHost gPanels;
bruma::platform::Audio gAudio;
bruma::platform::Network gNetwork;
bruma::platform::Bluetooth gBluetooth;
bruma::platform::Radio gRadio;
bruma::platform::Notifications gNotifications;
bruma::platform::Brightness gBrightness;
bruma::platform::SettingsStore gSettings;
bruma::shell::PowerPanel gPowerPanel;
bruma::shell::InputPanel gInputPanel;
bruma::shell::TrayPanel gTrayPanel;
bruma::platform::Battery gBattery;
bruma::platform::ForegroundApp gForeground;
bruma::platform::UserAccount gAccount;
bruma::platform::Media gMedia;
bruma::core::ClipboardHistory gClipboardHistory;
bruma::platform::ClipboardWatcher gClipboardWatcher;
bruma::core::ConnectionTracker gConnections;
std::map<wchar_t, std::wstring> gDriveNames; // announced drives, by letter, for when they leave
// Set where a notice is raised outside the tick, so the next tick repaints the bar.
std::atomic<bool> gNoticeFresh{false};
const ULONGLONG gStartedAtMs = GetTickCount64();
constexpr ULONGLONG kNoticeQuietMs = 10000;
bruma::shell::BatteryPanel gBatteryPanel;
bruma::shell::CalendarPanel gCalendarPanel;
bruma::shell::AppMenuPanel gAppMenuPanel;
bruma::platform::UpdateChecker gUpdates;
bruma::shell::AccountPanel gAccountPanel;
bruma::shell::IslandPanel gIslandPanel;
bruma::shell::MediaPage gMediaPage;
bruma::shell::ClipboardPage gClipboardPage;
bruma::platform::Wallpapers gWallpapers;
bruma::shell::WallpaperPage gWallpaperPage;
bruma::platform::TimerService gTimers;
bruma::platform::WeatherService gWeather;
bruma::platform::LyricsService gLyrics;
bruma::platform::AudioSpectrum gSpectrum;
bruma::platform::SpotifyLibrary gSpotify;
bruma::platform::Hotkeys gHotkeys;
bruma::shell::SnipTool gSnip;
bruma::shell::ColorPicker gPicker;
bruma::shell::Spotlight gSpotlight;
bruma::shell::Explorer gExplorer;
bruma::shell::SettingsWindow gSettingsWindow;
bruma::shell::PopupMenu gBarMenu; // the right click on the bar
bruma::shell::TourWindow gTourWindow;
bruma::platform::FolderHandoff gFolders;
bool gLyricsOn = false;
bruma::platform::MicPrivacy gMicPrivacy;
bool gMicDot = false;
bool gWeatherOn = false;
int gLyricsOffsetMs = 0;
bruma::shell::TimerPage gTimerPage;
bruma::shell::WeatherPage gWeatherPage;
// The collapsed island goes to the widget that saw activity last: when music began
// playing, or when a timer was last started, paused or changed.
long long gMediaStamp = 0;
long long gTimerStamp = 0;
bool gMediaWasPlaying = false;
unsigned gTimerRevision = ~0u;
bruma::platform::Tray gTray;
bruma::core::TrayChoices gTrayChoices;

// The icons on the bar, left to right: what the bar draws and what a click on it
// means. Rebuilt whenever the tray or the user's choices change.
std::vector<HICON> gBarIcons;
std::vector<bruma::core::TrayId> gBarIconIds;
// Set by the tray's window, which can be called into at any message; the bar
// picks the change up on its next tick.
bool gTrayDirty = true;

constexpr wchar_t kClassName[] = L"BrumaBar";
constexpr UINT_PTR kTimerId = 1;
constexpr UINT kTimerMs = 250;
constexpr UINT_PTR kLyricTimerId = 2;
constexpr UINT kLyricFrameMs = 16;
// A global shortcut fired (wParam = the chord id); see platform/hotkeys.
constexpr UINT kWmHotkey = WM_APP + 2; // WM_APP + 1 is the appbar's
constexpr UINT kWmApplyHotkeys = WM_APP + 3; // a shortcut switch changed: rebuild the table
constexpr UINT kWmApplyDock = WM_APP + 4;    // dock.enabled changed: start or stop the Dock
constexpr UINT kWmApplyExplorer = WM_APP + 7; // explorer.enabled changed
constexpr ULONG_PTR kCopyOpenFolder = 0x42464F31; // WM_COPYDATA from `Bruma.exe --open`: a folder to open
constexpr UINT kWmCloseApp = WM_APP + 6;     // wParam: 1 closes Bruma and opens it again
constexpr UINT kWmApplyIsland = WM_APP + 9;  // an island option changed: apply it on the UI thread
constexpr UINT kWmApplyBar = WM_APP + 5;    // bar.enabled changed: show or hide the bar
constexpr int kHotkeySnip = 1;
constexpr int kHotkeyWinTap = 2;
constexpr int kHotkeyWinE = 3;
constexpr int kHotkeyWinI = 4;
constexpr int kHotkeySpotlight = 5; // the user's own Spotlight chord
constexpr float kWindowHeightDip =
    bruma::ui::theme::BarMarginY * 2.0f + bruma::ui::theme::BarHeight;

// The bar window, for callbacks that open a panel from outside the bar's WndProc.
HWND gBarWindow = nullptr;

bool gHiddenForFullscreen = false;
bool gTrackingMouse = false;

using Slot = bruma::shell::Slot;

// Pointer position in DIPs, from window-relative pixel coordinates.
D2D1_POINT_2F ToDip(HWND hwnd, LPARAM lParam) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    const float scale = 96.0f / static_cast<float>(dpi);
    const int x = static_cast<short>(LOWORD(lParam));
    const int y = static_cast<short>(HIWORD(lParam));
    return D2D1::Point2F(x * scale, y * scale);
}

int WindowHeightPx(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    return MulDiv(static_cast<int>(kWindowHeightDip), static_cast<int>(dpi), 96);
}

// Maximised windows stop the bar's side margin short of the screen edges, when the setting is on.
void ApplyMaximizedMargin(HWND hwnd) {
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;
    const int px = MulDiv(static_cast<int>(bruma::ui::theme::BarMarginX), static_cast<int>(dpi), 96);
    bruma::platform::SetPrimarySideMargins(gSettings.Bool("bar.enabled") && gSettings.Bool("bar.maximized_margin") ? px : 0);
}

void Paint(HWND hwnd);

// Closes Bruma, or closes it and starts it again. Closing waits for a running file operation (cutting it short
// could lose files), and while it waits nothing else answers, so the question comes first. The new process waits
// for this one to end before it takes the single-instance lock.
void CloseBruma(HWND hwnd, bool restart) {
    if (gExplorer.Busy() &&
        MessageBoxW(hwnd, Tr(L"The file explorer is still working on files.\n\nClosing Bruma now waits until it finishes. Close anyway?"),
                    L"Bruma", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
        return;
    }
    if (restart) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring command = L"\"" + std::wstring(exe) + L"\" --restart " + std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION started{};
        if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &started)) {
            CloseHandle(started.hThread);
            CloseHandle(started.hProcess);
        } else {
            bruma::core::Log(L"app: the restart could not start a new Bruma");
            return; // closing now would leave nothing running
        }
    }
    DestroyWindow(hwnd);
}

// Bruma's file explorer is one switch, `explorer.enabled`. On: Win+E, the folders other programs open ("Show in
// folder", a folder path run from anywhere: Explorer's own windows are taken over and Bruma holds the verb that
// ShellExecute uses for a folder) and the Open and Save dialogs are all Bruma's. Off: all of it goes back to
// Windows. Closing Bruma also gives the folder handler back. The dialog component stays registered while Bruma
// runs, on or off: COM keeps the server a program first got, so one that made a dialog while it was unregistered
// would never see it later; the component itself answers with the system dialog when the switch is off or Bruma
// is not running.
void ApplyExplorer() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dialogDll = exe;
    dialogDll.erase(dialogDll.find_last_of(L'\\') + 1);
    dialogDll += L"BrumaDialog.dll";
    // No dll beside Bruma.exe (a development build): the dialogs stay the system's.
    if (GetFileAttributesW(dialogDll.c_str()) != INVALID_FILE_ATTRIBUTES && bruma::platform::EnableDialogHook(dialogDll)) {
        bruma::platform::EnsureDialogProgramList();
    }
    if (gSettings.Bool("explorer.enabled")) {
        gFolders.Start([](const std::wstring& folder, const std::wstring& selected) { gExplorer.Open(folder, selected); });
        bruma::platform::InstallFolderVerb(exe);
    } else {
        gFolders.Stop();
        bruma::platform::RemoveFolderVerb();
    }
}

// Where Bruma's own "open a folder" goes: its explorer, or Windows' when the user turned Files off.
void OpenInExplorer(const std::wstring& folder = {}, const std::wstring& selected = {}) {
    if (gSettings.Bool("explorer.enabled")) {
        gExplorer.Open(folder, selected);
    } else if (!selected.empty()) {
        ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"/select,\"" + selected + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        ShellExecuteW(nullptr, L"open", folder.empty() ? L"explorer.exe" : folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

// The strip the bar reserves at the top: only while the bar is on.
void ReserveBar(HWND hwnd) {
    if (gSettings.Bool("bar.enabled")) bruma::platform::ReserveSpace(hwnd, WindowHeightPx(hwnd));
}

// Shows or hides the bar and gives or takes its strip at the top. Windows ignores an appbar that reserves no
// height, so turning the bar off removes the appbar and turning it on registers it again; the window is shown
// before it reserves, or the reservation is lost. The window stays alive: it hosts the timers, the tray and the hotkeys.
void ApplyBar(HWND hwnd) {
    static bool registered = false;
    if (!registered) {
        if (!bruma::platform::RegisterAppBar(hwnd)) bruma::core::Log(L"app: appbar registration failed");
        registered = true;
    }
    if (gSettings.Bool("bar.enabled")) {
        if (!gHiddenForFullscreen) ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        bruma::platform::ReserveSpace(hwnd, WindowHeightPx(hwnd));
        bruma::platform::SetTopOfPrimary(WindowHeightPx(hwnd));
        Paint(hwnd);
    } else {
        gPanels.HideAll();
        ShowWindow(hwnd, SW_HIDE);
        bruma::platform::ReserveSpace(hwnd, 0);
        bruma::platform::SetTopOfPrimary(0);
    }
    ApplyMaximizedMargin(hwnd);
}

// A slot's pointer target in screen pixels; the bar window has no frame, so the
// window origin is the client origin.
RECT IconRectPx(HWND hwnd, UINT dpi, Slot slot) {
    RECT bar{};
    GetWindowRect(hwnd, &bar);
    const D2D1_RECT_F icon = gBar.HitRectDip(slot);
    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    return RECT{bar.left + px(icon.left), bar.top + px(icon.top), bar.left + px(icon.right),
                bar.top + px(icon.bottom)};
}

void Paint(HWND hwnd);

// The right pill the user arranged; an empty or broken list reads as the default row.
std::vector<int> BarIcons() {
    std::vector<int> icons = bruma::core::ParseSystemIcons(gSettings.Text("bar.icons"));
    return icons.empty() ? bruma::core::ParseSystemIcons(bruma::core::DefaultSystemIcons()) : icons;
}

float BarIconGap() {
    const std::string spacing = gSettings.Text("bar.spacing");
    return spacing == "compact" ? 5.0f : spacing == "wide" ? 12.0f : 8.0f;
}

float gAppliedOpacity = -1.0f;
int gAppliedAccent = -2; // what the palette was last built with; -1 is the palette's own colour

// The accent the user chose as 0xRRGGBB, or -1 for the palette's own.
int AccentChoice() {
    const std::string name = gSettings.Text("appearance.accent");
    if (name == "blue") return 0x5B9CF0;
    if (name == "violet") return 0xA088EC;
    if (name == "green") return 0x5FBE86;
    if (name == "orange") return 0xE8984F;
    if (name == "rose") return 0xE8869F;
    if (name == "windows") {
        DWORD argb = 0;
        BOOL opaque = FALSE;
        if (SUCCEEDED(DwmGetColorizationColor(&argb, &opaque))) return static_cast<int>(argb & 0xFFFFFF);
    }
    return -1;
}

float OpacityChoice() {
    const std::string name = gSettings.Text("appearance.surfaces");
    return name == "glass" ? 0.72f : name == "soft" ? 0.88f : 1.0f;
}

float CornerChoice() {
    const std::string name = gSettings.Text("appearance.corners");
    return name == "sharp" ? 0.3f : name == "round" ? 1.4f : 1.0f;
}

// Picks the dark or light palette from the user's choice (and Windows' own setting when it is "system"),
// then has every window draw again. Cheap when nothing changed.
void ApplyTheme(HWND bar) {
    const bool light = bruma::core::UseLightTheme(
        bruma::core::ParseThemeMode(gSettings.Text("appearance.theme")), !bruma::platform::AppsUseDarkTheme());
    const int accent = AccentChoice();
    const float corners = CornerChoice();
    const float opacity = OpacityChoice();
    if (bar && light == bruma::ui::theme::IsLight() && accent == gAppliedAccent && corners == bruma::ui::theme::CornerScale() &&
        opacity == gAppliedOpacity) {
        return;
    }
    gAppliedAccent = accent;
    gAppliedOpacity = opacity;
    bruma::ui::theme::SetOpacity(opacity);
    bruma::ui::theme::SetAccent(accent);
    bruma::ui::theme::SetCornerScale(corners);
    bruma::ui::theme::Apply(light);
    if (bar) Paint(bar);
    gDock.Repaint();
    bruma::platform::InvalidateOwnWindows();
}

void Paint(HWND hwnd) {
    RECT client{};
    GetClientRect(hwnd, &client);
    UINT dpi = GetDpiForWindow(hwnd);
    if (dpi == 0) dpi = 96;

    if (!gSurface.Valid()) {
        if (!gSurface.Attach(gDevice, hwnd, client.right, client.bottom,
                             static_cast<float>(dpi))) {
            bruma::core::Log(L"app: surface attach failed");
            return;
        }
    } else if (!gSurface.Resize(gDevice, client.right, client.bottom)) {
        bruma::core::Log(L"app: surface resize failed");
        return;
    }

    if (!gBar.Paint(gDevice, gSurface)) bruma::core::Log(L"app: paint failed");
}

// Brings the bar and the tray panel in line with the tray: of the icons apps have
// not hidden themselves, only the ones the user chose to show are on the bar. The
// "more" button is there whenever the tray has any icon, since it is the way to
// choose.
// Returns true when the bar must repaint.
bool SyncTray() {
    gTrayDirty = false;
    gBarIcons.clear();
    gBarIconIds.clear();
    bool any = false;
    for (const bruma::core::TrayIcon& icon : gTray.Registry().Icons()) {
        if (icon.hidden || !icon.icon) continue;
        any = true;
        if (!gTrayChoices.Shown(gTray.StableName(icon))) continue;
        gBarIcons.push_back(reinterpret_cast<HICON>(icon.icon));
        gBarIconIds.push_back(icon.id);
    }
    gTrayPanel.Refresh();
    return gBar.SetTray(gBarIcons, any, gTray.Revision());
}

void ClickTrayIcon(const bruma::core::TrayId& id, UINT button) {
    POINT cursor{};
    GetCursorPos(&cursor);
    gTray.Click(id, button, cursor);
}

void UpdateForFullscreen(HWND hwnd) {
    const bool fullscreen = bruma::platform::ForegroundIsFullscreen(hwnd);
    if (fullscreen == gHiddenForFullscreen) return;
    gHiddenForFullscreen = fullscreen;

    if (fullscreen) {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }

    if (!gSettings.Bool("bar.enabled")) return; // the bar is off: nothing comes back
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    Paint(hwnd);
}

// Runs the timers (fire, save, ring) and tells the bar what to show of the foremost one.
// A timer that starts ringing brings the island to the front on its page. Returns true
// when the bar changed.
// The line of the lyrics being sung and how much of it is sung, for the collapsed island;
// empty when nothing is playing, the song has no timed lyrics yet, or it is between lines.
bruma::shell::Bar::LyricGlance CurrentLyric() {
    const bruma::core::MediaState media = gMedia.State();
    const bruma::core::MediaTimeline timeline = gMedia.Timeline();
    gLyrics.Follow(gLyricsOn && media.active, media.title, media.artist, timeline.durationMs);
    bruma::shell::Bar::LyricGlance none;
    if (!media.playing) return none;
    const bruma::platform::LyricsState lyrics = gLyrics.Current();
    if (lyrics.kind != bruma::platform::LyricsState::Kind::Found || !lyrics.synced) return none;
    const long long position = timeline.positionMs + gLyricsOffsetMs;
    const int index = bruma::core::CurrentLyricLine(*lyrics.lines, position);
    if (index < 0) return none;
    return {(*lyrics.lines)[static_cast<size_t>(index)].text,
            bruma::core::LyricLineProgress(*lyrics.lines, index, position)};
}

// Puts the island in the state its options ask for, at launch and whenever one changes. UI thread.
void ApplyIslandOptions() {
    // A yellow dot beside the collapsed island while an app uses the microphone.
    gMicDot = gSettings.Bool("mic.dot");

    // The lyrics ask lrclib.net for the song playing; `lyrics.offset` (ms) shifts the timing, positive for earlier.
    // Whether the collapsed island shows them is `lyrics.bar`, read each time.
    gLyricsOn = gSettings.Bool("lyrics");
    if (gLyricsOn) gLyrics.Start(); // a no-op once running; off, nothing asks for a song any more
    gMediaPage.SetLyricsButton(gLyricsOn && gSettings.Bool("lyrics.button"));
    gLyricsOffsetMs = gSettings.Int("lyrics.offset");
    gMediaPage.SetLyricsOffsetMs(gLyricsOffsetMs);

    // The weather asks the network; `weather.lat` and `weather.lon` pin a place instead of finding it from the public IP.
    gWeatherOn = gSettings.Bool("weather");
    if (gWeatherOn) {
        bruma::platform::WeatherService::Place place;
        const std::string lat = gSettings.Text("weather.lat");
        const std::string lon = gSettings.Text("weather.lon");
        if (!lat.empty() && !lon.empty()) {
            char* latEnd = nullptr;
            char* lonEnd = nullptr;
            const double latitude = std::strtod(lat.c_str(), &latEnd);
            const double longitude = std::strtod(lon.c_str(), &lonEnd);
            place.fixed = *latEnd == '\0' && *lonEnd == '\0' && latitude >= -90.0 &&
                          latitude <= 90.0 && longitude >= -180.0 && longitude <= 180.0;
            place.latitude = latitude;
            place.longitude = longitude;
        }
        // shortcut: once started it keeps polling after `weather` goes off (it is only hidden); a restart stops it.
        gWeather.Start(place);
    }

    // The user may drop pages; with all of them off the island would be empty, so Media stays.
    const bool anyPage = gSettings.Bool("island.weather") || gSettings.Bool("island.timers") ||
                         gSettings.Bool("island.clipboard") || gSettings.Bool("island.wallpaper");
    std::vector<bruma::shell::IslandPage*> pages;
    if (gSettings.Bool("island.media") || !anyPage) pages.push_back(&gMediaPage);
    // The weather before the timers; a running timer still opens first, being live.
    if (gSettings.Bool("island.weather")) pages.push_back(&gWeatherPage);
    if (gSettings.Bool("island.timers")) pages.push_back(&gTimerPage);
    if (gSettings.Bool("island.clipboard")) pages.push_back(&gClipboardPage);
    if (gSettings.Bool("island.wallpaper")) pages.push_back(&gWallpaperPage);
    gIslandPanel.SetPages(std::move(pages));
}

// Feeds the collapsed island its lyric and, while there is one on show or the island is
// still settling, a frame timer so the sweep runs smoothly; it stops when the lyric goes.
bool UpdateLyricBar(HWND hwnd) {
    static bool framing = false;
    // With the lyrics off the island never asks for them; the frame timer still serves a
    // title that scrolls.
    const bool changed = gBar.SetLyric(gLyricsOn && gSettings.Bool("lyrics.bar") ? CurrentLyric() : bruma::shell::Bar::LyricGlance{});
    const bool wanted = gBar.LyricActive() || gBar.MarqueeActive();
    if (wanted && !framing) framing = SetTimer(hwnd, kLyricTimerId, kLyricFrameMs, nullptr) != 0;
    else if (!wanted && framing) {
        KillTimer(hwnd, kLyricTimerId);
        framing = false;
    }
    return changed || gBar.MarqueeActive();
}

bool SyncTimers() {
    namespace core = bruma::core;
    const long long now = bruma::platform::TimerService::NowMs();
    const bool rang = gTimers.Poll();

    const bool playing = gMedia.State().playing;
    if (playing && !gMediaWasPlaying) gMediaStamp = now;
    gMediaWasPlaying = playing;
    if (gTimers.Set().Revision() != gTimerRevision) {
        gTimerRevision = gTimers.Set().Revision();
        gTimerStamp = now;
    }

    bruma::shell::Bar::TimerGlance glance;
    if (const core::Timer* timer = gTimers.Set().Foremost(now)) {
        glance.active = true;
        glance.ringing = timer->ringing;
        glance.paused = timer->paused;
        glance.flash = timer->ringing && ((now / 500) & 1) == 0;
        glance.fraction = gTimers.Set().Fraction(*timer, now);
        glance.time = core::FormatRemaining(gTimers.Set().Remaining(*timer, now));
        glance.label = timer->label;
        glance.preferred = gTimerStamp >= gMediaStamp;
        if (timer->ringing) {
            for (const core::Timer& other : gTimers.Set().Items()) {
                if (other.ringing && other.id != timer->id) ++glance.moreRinging;
            }
        }
    }
    const bool changed = gBar.SetTimer(glance);

    if (rang && gBarWindow) {
        UINT dpi = GetDpiForWindow(gBarWindow);
        if (dpi == 0) dpi = 96;
        RECT barRect{};
        GetWindowRect(gBarWindow, &barRect);
        gPanels.Show(Slot::Island, static_cast<float>(dpi), IconRectPx(gBarWindow, dpi, Slot::Island),
                     barRect);
    }
    return changed;
}

// The button of the collapsed island while it shows a timer: a ringing one is
// stopped, a paused one resumes, a running one pauses.
void ToggleForemostTimer() {
    const long long now = bruma::platform::TimerService::NowMs();
    const bruma::core::Timer* timer = gTimers.Set().Foremost(now);
    if (!timer) return;
    const auto id = timer->id;
    if (timer->ringing) gTimers.Set().Remove(id);
    else if (timer->paused) gTimers.Set().Resume(id, now);
    else gTimers.Set().Pause(id, now);
}

// A drive was unplugged: it is gone, so the name it had comes from when it arrived.
// A notice on the collapsed island, unless the user switched that kind off in the settings.
bool SetNoticeIf(const char* key, const bruma::core::IslandNotice& notice) {
    return gSettings.Bool(key) && gBar.SetNotice(notice);
}

bool SetDriveGoneNotice(unsigned long unitMask) {
    using namespace bruma;
    const std::wstring letters = core::DriveLettersFromMask(unitMask);
    if (letters.empty()) return false;
    const auto known = gDriveNames.find(letters[0]);
    if (known == gDriveNames.end()) return false; // never announced (fixed disk, network share)
    const std::wstring title = known->second;
    gDriveNames.erase(known);
    core::Log(L"island: drive %lc: removed", letters[0]);
    return SetNoticeIf("notice.drives", {L"", title, Format(Tr(L"Disconnected \u00B7 {0}:"), {std::wstring_view(&letters[0], 1)})});
}

// A drive was plugged in: "Backup  Connected - E:" on the island. True when the bar changed.
bool SetDriveNotice(unsigned long unitMask) {
    using namespace bruma;
    const std::wstring letters = core::DriveLettersFromMask(unitMask);
    if (letters.empty()) return false;
    const std::wstring root = std::wstring(1, letters[0]) + L":\\";
    const UINT type = GetDriveTypeW(root.c_str());
    if (type != DRIVE_REMOVABLE && type != DRIVE_FIXED) return false;
    wchar_t label[MAX_PATH + 1] = L"";
    GetVolumeInformationW(root.c_str(), label, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0);
    const std::wstring title = label[0] ? label : (type == DRIVE_REMOVABLE ? Tr(L"USB drive") : Tr(L"Drive"));
    gDriveNames[letters[0]] = title;
    core::Log(L"island: drive %lc: connected", letters[0]);
    return SetNoticeIf("notice.drives", {L"\uE88E", title, Format(Tr(L"Connected \u00B7 {0}:"), {std::wstring_view(&letters[0], 1)})});
}

bool gSnipHotkey = false; // the snip tool started and may take Win+Shift+S

// Builds the shortcut table from the settings and starts the hook, so a switch takes effect at once:
// the hook is stopped, refilled and started again (the table never changes while it runs).
void ApplyHotkeys(HWND hwnd) {
    using namespace bruma;
    gHotkeys.Stop();
    gHotkeys.Clear();
    const bool snip = gSnipHotkey && gSettings.Bool("snip.intercept");
    const bool spotlight = gSettings.Bool("spotlight.enabled");
    const bool winKey = spotlight && gSettings.Bool("spotlight.win_key");
    // The chord only counts while the Windows key is off; unreadable or reserved text registers nothing.
    std::optional<core::Chord> chord;
    if (spotlight && !winKey) chord = core::ParseChordText(gSettings.Text("spotlight.hotkey"));
    if (chord && !core::IsValidSpotlightChord(*chord)) chord.reset();
    const bool winE = gSettings.Bool("explorer.enabled");
    const bool winI = gSettings.Bool("settings.win_i");
    if (snip) gHotkeys.Add({kHotkeySnip, 'S', core::Modifiers{true, true, false, false}});
    if (winKey) gHotkeys.AddWinTap(kHotkeyWinTap);
    if (winE) gHotkeys.Add({kHotkeyWinE, 'E', core::Modifiers{true, false, false, false}});
    if (winI) gHotkeys.Add({kHotkeyWinI, 'I', core::Modifiers{true, false, false, false}});
    if (chord) {
        chord->id = kHotkeySpotlight;
        gHotkeys.Add(*chord);
    }
    if ((snip || winKey || chord || winE || winI) && !gHotkeys.Start(hwnd, kWmHotkey)) core::Log(L"app: hotkeys start failed");
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    using namespace bruma;

    switch (message) {
    case kWmApplyHotkeys:
        ApplyHotkeys(hwnd);
        return 0;
    case kWmApplyBar:
        ApplyBar(hwnd);
        return 0;
    case kWmApplyIsland:
        ApplyIslandOptions();
        return 0;
    case kWmApplyDock:
        // The Windows taskbar is hidden only while the Dock replaces it. Init, Start, Stop and Shutdown are all
        // no-ops when already in that state, so the switch can flip as often as it likes.
        if (gSettings.Bool("dock.enabled")) {
            gWindowsTaskbar.Init();
            if (!gDock.Start(reinterpret_cast<HINSTANCE>(GetWindowLongPtrW(hwnd, GWLP_HINSTANCE)), gDevice, gSettings, &gWindowsTaskbar,
                             &gMedia)) {
                gWindowsTaskbar.Shutdown();
            }
        } else {
            gDock.Stop();
            gWindowsTaskbar.Shutdown();
        }
        return 0;
    case kWmHotkey:
        // The feature behind the shortcut opens here, on the UI thread; the hook only posted.
        if (wParam == kHotkeySnip) gSnip.Trigger();
        if ((wParam == kHotkeyWinTap || wParam == kHotkeySpotlight) && gSettings.Bool("spotlight.enabled")) gSpotlight.Trigger();
        if (wParam == kHotkeyWinE) gExplorer.Open();
        if (wParam == kHotkeyWinI) gSettingsWindow.Toggle();
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd, &paint);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_DEVICECHANGE:
        // Broadcast to every top-level window. A device node coming or going is the one
        // sign of a Bluetooth connection the watcher can miss; a volume arriving is a drive.
        if (wParam == DBT_DEVNODES_CHANGED) {
            gBluetooth.Nudge();
        } else if (wParam == DBT_DEVICEREMOVECOMPLETE && lParam) {
            const auto* header = reinterpret_cast<const DEV_BROADCAST_HDR*>(lParam);
            if (header->dbch_devicetype == DBT_DEVTYP_VOLUME) {
                const auto* volume = reinterpret_cast<const DEV_BROADCAST_VOLUME*>(lParam);
                if (!(volume->dbcv_flags & (DBTF_MEDIA | DBTF_NET)) && SetDriveGoneNotice(volume->dbcv_unitmask)) {
                    Paint(hwnd);
                }
            }
        } else if (wParam == DBT_DEVICEARRIVAL && lParam) {
            const auto* header = reinterpret_cast<const DEV_BROADCAST_HDR*>(lParam);
            if (header->dbch_devicetype == DBT_DEVTYP_VOLUME) {
                const auto* volume = reinterpret_cast<const DEV_BROADCAST_VOLUME*>(lParam);
                if (!(volume->dbcv_flags & (DBTF_MEDIA | DBTF_NET)) && SetDriveNotice(volume->dbcv_unitmask)) {
                    Paint(hwnd);
                }
            }
        }
        return TRUE;
    case platform::kAppBarMessage:
        switch (lParam) {
        case ABN_POSCHANGED:
            ReserveBar(hwnd);
            Paint(hwnd);
            break;
        case ABN_FULLSCREENAPP:
            UpdateForFullscreen(hwnd);
            break;
        default:
            break;
        }
        return 0;
    case WM_TIMER: {
        if (wParam == kLyricTimerId) {
            if (UpdateLyricBar(hwnd)) Paint(hwnd);
            return 0;
        }
        bool dirty = gBar.Tick();
        if (gForeground.Poll() && gBar.SetAppName(gForeground.Name())) dirty = true;
        {
            // One desktop has nothing to switch between, so no dots.
            const bruma::core::DesktopState desktops = bruma::platform::ReadDesktops();
            if (gBar.SetDesktops(desktops.count < 2 ? 0 : desktops.count, desktops.active)) dirty = true;
        }
        {
            std::vector<uint8_t> picture;
            int picturePx = 0;
            if (gAccount.TakePicture(picture, picturePx)) {
                gBar.SetAvatar(std::move(picture), picturePx);
                dirty = true;
            }
        }
        if (gBar.SetMedia(gMedia.State())) dirty = true;
        if (UpdateLyricBar(hwnd)) dirty = true;
        if (gMicDot) {
            gMicPrivacy.Poll();
            if (gBar.SetMicInUse(gMicPrivacy.InUse(), gMicPrivacy.App())) dirty = true;
        }
        if (SyncTimers()) dirty = true;
        if (gBar.SetWeather(gWeatherOn ? gWeather.Current() : bruma::core::Weather{})) dirty = true;
        {
            std::vector<uint8_t> art;
            int artPx = 0;
            if (gMedia.TakeArt(art, artPx)) {
                gBar.SetMediaArt(std::move(art), artPx);
                dirty = true;
            }
        }
        gTray.Keepalive();
        if (gTrayDirty && SyncTray()) dirty = true;
        if (gBar.RefreshSystemState()) dirty = true;
        if (gBattery.Poll()) dirty = true;
        if (gBar.SetUnread(gNotifications.Count() > 0)) dirty = true;
        // The Bluetooth model stays live whether or not its panel is open. While
        // the panel is on screen the model reads on the panel's own cadence, so a
        // device that powers off stops looking connected; hidden, only events
        // read. The panel is a window of its own, so a change repaints it and
        // never the bar: nothing in the bar renders Bluetooth yet.
        if (gBluetooth.Poll(gBluetoothPanel.Visible())) {
            gBluetoothPanel.Refresh();
            // Devices already connected when Bruma starts are read in the first seconds; they are not news.
            const bool settled = GetTickCount64() - gStartedAtMs > kNoticeQuietMs;
            const std::vector<std::wstring> arrived = gConnections.Observe(gBluetooth.Devices());
            // With the radio off every device drops at once, which is the switch and not news.
            const std::vector<std::wstring> left = gBluetooth.Adapter() == bruma::core::BluetoothAdapterState::On
                                                       ? gConnections.Left()
                                                       : std::vector<std::wstring>{};
            if (settled && !left.empty()) {
                PlaySoundW(L"DeviceDisconnect", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);
                if (SetNoticeIf("notice.bluetooth", {bruma::ui::theme::glyph::Bluetooth, left.front(), Tr(L"Disconnected")})) dirty = true;
            }
            for (const std::wstring& name : arrived) {
                core::Log(L"island: bluetooth device connected%ls", settled ? L"" : L" (too early to announce)");
                if (!settled) continue;
                // The sound Windows plays for a USB device, so a Bluetooth connection is heard the same way
                // (and follows the user's sound scheme).
                PlaySoundW(L"DeviceConnect", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);
                if (SetNoticeIf("notice.bluetooth", {bruma::ui::theme::glyph::Bluetooth, name, Tr(L"Connected")})) dirty = true;
            }
        }
        if (gBar.ExpireNotice()) dirty = true;
        if (gNoticeFresh.exchange(false)) dirty = true;
        if (dirty) Paint(hwnd);
        gPanels.Tick();
        {
            // The Control Center already lists what arrives, and a hidden bar
            // (a fullscreen app) means nothing should pop over it.
            UINT dpi = GetDpiForWindow(hwnd);
            RECT barRect{};
            GetWindowRect(hwnd, &barRect);
            // A new release found by the automatic check is announced once, with a click that opens Updates.
            static std::string announced;
            const platform::UpdateStatus found = gUpdates.Status();
            if (found.available && gSettings.Bool("updates.check") && found.release.tag != announced) {
                announced = found.release.tag;
                const std::string& tag = found.release.tag;
                const std::wstring version(tag.begin() + (tag.size() > 1 && tag[0] == 'v' ? 1 : 0), tag.end());
                core::NotificationEntry entry;
                entry.app = L"Bruma";
                entry.title = Format(Tr(L"Bruma {0} is available"), {version});
                entry.body = Tr(L"Click to see what's new and update");
                gToast.Announce(entry, [] { gSettingsWindow.OpenUpdates(); });
            }
            gToast.Tick(gNotifications, static_cast<float>(dpi ? dpi : 96), barRect,
                        !gControlCenter.Visible() && !gHiddenForFullscreen);
        }
        // The radio can also be switched from Windows itself; the panel is
        // repainted only when the cached state actually moved.
        if (gRadio.Poll()) gNetworkPanel.Refresh();
        UpdateForFullscreen(hwnd);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        // The system sends this before the click activates the bar, and that
        // activation is what closes an open panel. This is the last point that
        // still sees which panel the click found open.
        gPanels.OnMouseActivate();
        // Activating the bar is what grants this process the foreground, which
        // is what lets the panel's SetForegroundWindow succeed.
        return MA_ACTIVATE;
    case WM_MOUSEMOVE: {
        if (!gTrackingMouse) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            gTrackingMouse = TrackMouseEvent(&track) != FALSE;
        }
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        if (gBar.OnMouseMove(point.x, point.y)) Paint(hwnd);
        {
            std::wstring text;
            D2D1_RECT_F rect{};
            RECT screen{};
            if (gBar.TipAt(point.x, point.y, text, rect)) {
                UINT dpi = GetDpiForWindow(hwnd);
                if (dpi == 0) dpi = 96;
                const float scale = static_cast<float>(dpi) / 96.0f;
                POINT origin{0, 0};
                ClientToScreen(hwnd, &origin);
                screen = {origin.x + static_cast<LONG>(rect.left * scale), origin.y + static_cast<LONG>(rect.top * scale),
                          origin.x + static_cast<LONG>(rect.right * scale), origin.y + static_cast<LONG>(rect.bottom * scale)};
            }
            gBarTip.Hover(text, L"", screen);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        gBarTip.Hide();
        gTrackingMouse = false;
        if (gBar.OnMouseLeave()) Paint(hwnd);
        return 0;
    case WM_LBUTTONDOWN: {
        gBarTip.Hide();
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        gPanels.OnPress(gBar.SlotAt(point.x, point.y));
        return 0;
    }
    case WM_LBUTTONUP: {
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        // An app's tray icon: the click belongs to that app.
        const int trayIcon = gBar.TrayIconAt(point.x, point.y);
        if (trayIcon >= 0 && trayIcon < static_cast<int>(gBarIconIds.size())) {
            gPanels.HideAll();
            ClickTrayIcon(gBarIconIds[static_cast<size_t>(trayIcon)], WM_LBUTTONUP);
            return 0;
        }
        if (gBar.OnPlayPause(point.x, point.y)) {
            if (gBar.ShowsTimer()) ToggleForemostTimer();
            else gMedia.PlayPause();
            return 0;
        }
        const int desktop = gBar.DesktopAt(point.x, point.y);
        if (desktop >= 0) {
            gPanels.HideAll();
            platform::SwitchDesktopTo(desktop, gBar.ActiveDesktop());
            return 0;
        }
        const Slot slot = gBar.SlotAt(point.x, point.y);
        UINT dpi = GetDpiForWindow(hwnd);
        if (dpi == 0) dpi = 96;
        RECT bar{};
        GetWindowRect(hwnd, &bar);
        if (gPanels.OnRelease(slot, static_cast<float>(dpi), IconRectPx(hwnd, dpi, slot), bar)) {
            return 0;
        }
        // No panel: the microphone click mutes or unmutes the capture endpoint and
        // the bar repaints only when the endpoint accepted the change.
        if (slot == Slot::Mic && gAudio.ToggleMic()) Paint(hwnd);
        if (slot == Slot::Picker) gPicker.Trigger();
        return 0;
    }
    case WM_DISPLAYCHANGE:
        ReserveBar(hwnd);
        gWindowsTaskbar.ReclaimWorkArea();
        ApplyMaximizedMargin(hwnd);
        Paint(hwnd);
        return 0;
    case WM_SETTINGCHANGE:
        // Explorer takes back the space of its hidden taskbar when the work area is recomputed.
        if (wParam == SPI_SETWORKAREA) {
            gWindowsTaskbar.ReclaimWorkArea();
            platform::ReapplySideMargins();
        }
        // Windows switched its light/dark setting.
        if (lParam && wcscmp(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) ApplyTheme(hwnd);
        break;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, target->left, target->top, target->right - target->left,
                     target->bottom - target->top, SWP_NOZORDER | SWP_NOACTIVATE);
        gSurface.Detach(gDevice);
        gPanels.HideAll();
        ReserveBar(hwnd);
        ApplyMaximizedMargin(hwnd);
        Paint(hwnd);
        return 0;
    }
    case WM_RBUTTONUP: {
        // A right click on an app's tray icon is that app's menu.
        const D2D1_POINT_2F point = ToDip(hwnd, lParam);
        const int trayIcon = gBar.TrayIconAt(point.x, point.y);
        if (trayIcon >= 0 && trayIcon < static_cast<int>(gBarIconIds.size())) {
            gPanels.HideAll();
            ClickTrayIcon(gBarIconIds[static_cast<size_t>(trayIcon)], WM_RBUTTONUP);
            return 0;
        }
        // Anywhere else on the bar: Bruma's own menu.
        gPanels.HideAll();
        POINT cursor{};
        GetCursorPos(&cursor);
        std::vector<bruma::shell::MenuItem> items;
        items.push_back({1, Tr(L"Settings"), false, true, false, L"\uE713"});
        items.push_back({0, L"", true});
        items.push_back({2, Tr(L"Restart Bruma"), false, true, false, L"\uE72C"});
        items.push_back({3, Tr(L"Quit Bruma"), false, true, true, L"\uE7E8"});
        gBarMenu.ShowAt(std::move(items), RECT{cursor.x, cursor.y, cursor.x, cursor.y}, platform::MonitorRect(hwnd),
                        [hwnd](int id) {
                            if (id == 1) gSettingsWindow.Toggle();
                            if (id == 2 || id == 3) PostMessageW(hwnd, kWmCloseApp, id == 2, 0);
                        });
        return 0;
    }
    case kWmApplyExplorer:
        ApplyExplorer();
        return 0;
    case WM_COPYDATA: {
        const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
        if (!data || data->dwData != kCopyOpenFolder || !data->lpData) return FALSE;
        const std::wstring folder(static_cast<const wchar_t*>(data->lpData), data->cbData / sizeof(wchar_t));
        // A browser's "Show in folder" waits 20 s for an Explorer window that never comes, fails, and then opens the folder
        // a second time: an open window on it is brought forward, so that retry (and a repeated click) opens no duplicate.
        gExplorer.Reveal(folder);
        return TRUE;
    }
    case kWmCloseApp:
        CloseBruma(hwnd, wParam != 0);
        return 0;
    case WM_ENDSESSION:
        // Windows may end the process right after this returns, without WM_DESTROY.
        // Banners Bruma turned off must come back now, or they stay off for good
        // when Bruma is not the next thing to start.
        if (wParam) {
            gToastSuppressor.Shutdown();
            gDock.Stop();
            platform::SetPrimarySideMargins(0);
            gWindowsTaskbar.Shutdown();
        }
        return 0;
    case WM_DESTROY:
        platform::SetPrimarySideMargins(0);
        platform::UnregisterAppBar(hwnd);
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

// `Bruma.exe --choose <request> <answer>`: only the explorer, in its choose state, for the file dialog
// replacement of other programs. Reads the request, shows the window, writes the chosen paths (one per
// line, nothing when cancelled) and exits: 0 when something was chosen, 1 when cancelled, 2 on a bad call.
// `Bruma.exe --open <folder>`: what Windows runs to open a folder once Bruma holds the verb. A running Bruma
// opens it in its explorer; otherwise the handler that was replaced gets it, or Windows Explorer when there was none.
int RunOpen() {
    using namespace bruma;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 2;
    std::wstring folder;
    for (int i = 1; i + 1 < argc; ++i) {
        if (wcscmp(argv[i], L"--open") == 0) {
            folder = argv[i + 1];
            break;
        }
    }
    LocalFree(argv);
    // A drive root arrives as `"C:\"`, whose backslash escapes the closing quote and leaves `C:"`.
    if (!folder.empty() && folder.back() == L'"') folder.back() = L'\\';
    if (folder.empty()) return 2;
    if (HWND running = FindWindowW(kClassName, nullptr)) {
        DWORD brumaPid = 0;
        GetWindowThreadProcessId(running, &brumaPid);
        AllowSetForegroundWindow(brumaPid); // this process was started by the click, so it may hand the foreground over
        COPYDATASTRUCT data{kCopyOpenFolder, static_cast<DWORD>(folder.size() * sizeof(wchar_t)), folder.data()};
        DWORD_PTR result = 0;
        if (SendMessageTimeoutW(running, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG, 3000, &result) && result) return 0;
    }
    std::wstring command = core::ExpandVerbCommand(platform::ReplacedFolderCommand(), folder);
    if (command.empty()) command = L"explorer.exe \"" + folder + L"\"";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION started{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &started)) return 3;
    CloseHandle(started.hThread);
    CloseHandle(started.hProcess);
    return 0;
}

int RunChooser(HINSTANCE instance) {
    using namespace bruma;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 2;
    std::wstring requestPath, answerPath;
    for (int i = 1; i + 2 < argc; ++i) {
        if (wcscmp(argv[i], L"--choose") == 0) {
            requestPath = argv[i + 1];
            answerPath = argv[i + 2];
            break;
        }
    }
    LocalFree(argv);
    std::wstring text;
    core::ChooseRequest request;
    if (requestPath.empty() || !platform::ReadTextFile(requestPath, text) || !core::ParseRequest(text, request)) return 2;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    gSettings.Load();
    platform::ApplyLanguage(gSettings.Text("language"));
    ApplyTheme(nullptr);
    if (!gExplorer.Start(instance)) return 2;
    int filter = -1;
    const std::vector<std::wstring> chosen = gExplorer.Choose(request, &filter);
    platform::WriteTextFile(answerPath, core::SerializeResult(chosen, filter));
    gFolders.Stop();
    gExplorer.Stop();
    return chosen.empty() ? 1 : 0;
}

} // namespace

// Packs the report, shows it in a file explorer with the zip selected, and opens the GitHub issue form.
void SendReport(bool crash) {
    std::thread([crash] {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const std::wstring zip = bruma::platform::BuildReport();
        if (!zip.empty()) OpenInExplorer(zip.substr(0, zip.rfind(L'\\')), zip);
        ShellExecuteW(nullptr, L"open", bruma::platform::IssueUrl(crash).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        CoUninitialize();
    }).detach();
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int) {
    using namespace bruma;

    if (commandLine && wcsncmp(commandLine, L"--choose", 8) == 0 && (commandLine[8] == L' ' || commandLine[8] == 0)) return RunChooser(instance); // no bar, no instance check

    // `--restart <pid>`: the Bruma that started this one is closing; wait for it, or the lock below still belongs to it.
    if (const wchar_t* restart = commandLine ? wcsstr(commandLine, L"--restart ") : nullptr) {
        if (HANDLE previous = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(wcstoul(restart + 10, nullptr, 10)))) {
            WaitForSingleObject(previous, 15000);
            CloseHandle(previous);
        }
    }

    if (commandLine && wcsncmp(commandLine, L"--open", 6) == 0 && commandLine[6] == L' ') return RunOpen(); // no bar, no instance check

    core::Log(L"app: start, log at %s", core::LogPath());
    platform::InstallCrashHandler();
    platform::RemoveStaleDialogHook(); // a dialog hook whose dll was deleted would break every Open/Save dialog

    // A bar owns an appbar reservation, a topmost window per monitor and global
    // timers. A second process cannot share any of that: it draws a second bar
    // over the same work area and doubles every poll. One instance, enforced by a
    // named mutex; the loser exits without touching anything.
    HANDLE singleInstance = CreateMutexW(nullptr, TRUE, L"Local\\Bruma.Bar.Singleton");
    if (singleInstance && GetLastError() == ERROR_ALREADY_EXISTS) {
        core::Log(L"app: another instance is already running; exiting");
        CloseHandle(singleInstance);
        return 0;
    }

    // Run at sign-in after a killed Bruma: put the notification banners back and
    // leave. Behind the instance check, so a running Bruma keeps what it owns.
    if (commandLine && wcsstr(commandLine, L"--repair-banners")) {
        gToastSuppressor.Repair();
        gWindowsTaskbar.Repair();
        core::Log(L"app: repaired banners and the Windows taskbar from a past run");
        CloseHandle(singleInstance);
        return 0;
    }

    // Brings Bruma back after a crash and puts the notification banners back.
    platform::StartGuard();

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Core Audio needs an apartment; the bar runs on the UI thread.
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        core::Log(L"app: CoInitializeEx failed");
        return 1;
    }

    if (!gDevice.Create()) {
        MessageBoxW(nullptr, Tr(L"Failed to create the Direct3D/DirectComposition device."), L"Bruma",
                    MB_ICONERROR);
        return 1;
    }
    // A fresh install has no settings file yet; that, and nothing else, makes the first-run tour open by itself.
    const bool freshInstall = GetFileAttributesW(core::Join(core::Join(core::RoamingAppData(), L"Bruma"), L"settings.ini").c_str()) == INVALID_FILE_ATTRIBUTES;
    gSettings.Load();
    platform::ApplyLanguage(gSettings.Text("language"));
    ApplyTheme(nullptr);
    gAudio.Init();
    gAudio.InitCapture();
    gNetwork.Init();
    // Needs the apartment CoInitializeEx already set up; no winrt::init_apartment.
    gBluetooth.Init();
    gRadio.Init();
    gNotifications.Init();
    gBrightness.Init();
    // `debug.battery` in settings.ini pretends there is a battery, for machines
    // without one: "55" is 55% on battery, "55c" charging, "55a" plugged in, "15"
    // low. Delete the key to go back to the real state.
    if (const std::string fake = gSettings.Text("debug.battery"); !fake.empty()) {
        core::BatteryState state;
        state.present = true;
        state.percent = std::clamp(atoi(fake.c_str()), 0, 100);
        const char suffix = fake.back();
        state.charging = suffix == 'c';
        state.onAc = suffix == 'c' || suffix == 'a';
        state.minutesLeft = state.onAc ? -1 : state.percent * 3;
        gBattery.Simulate(state);
    }
    gBattery.Poll();
    gBar.SetBattery(&gBattery);
    gAccount.Start(128);
    gMedia.Start();
    gSpectrum.Start();
    // Saving the song to the Spotify library needs an app registered by the user: its client
    // id goes in settings.ini as `spotify.client_id`. Without one the heart is not shown.
    gSpotify.Start(gSettings.Text("spotify.client_id"));
    gTimers.Start();
    // The folder the wallpaper tab shows; `wallpaper.dir` in settings.ini overrides it.
    {
        const std::string folder = gSettings.Text("wallpaper.dir");
        gWallpapers.SetFolder(folder.empty() ? bruma::platform::Wallpapers::DefaultFolder()
                                             : bruma::core::Utf8ToWide(folder));
        gWallpapers.Start();
    }
    // Its window hook is delivered through this thread's message loop.
    gToastSuppressor.Init();
    // The dock replaces the Windows taskbar, which must leave nothing on screen; without the dock it stays.
    if (gSettings.Bool("dock.enabled")) gWindowsTaskbar.Init();
    gDock.SetOpenFolder([](const std::wstring& path) { OpenInExplorer(path); });
    gDock.Start(instance, gDevice, gSettings, &gWindowsTaskbar, &gMedia);
    if (!gBar.Init(gDevice, gAudio, gNetwork)) {
        MessageBoxW(nullptr, Tr(L"Failed to create text resources."), L"Bruma", MB_ICONERROR);
        return 1;
    }
    gBar.SetAccountName(gAccount.Name());
    if (gForeground.Poll()) gBar.SetAppName(gForeground.Name());
    if (!gVolumePopover.Create(gDevice, instance, gAudio)) {
        core::Log(L"app: volume popover create failed");
    }
    if (!gPowerPanel.Create(gDevice, instance)) {
        core::Log(L"app: power panel create failed");
    }
    if (!gInputPanel.Create(gDevice, instance)) {
        core::Log(L"app: input panel create failed");
    }
    if (!gNetworkPanel.Create(gDevice, instance, gNetwork, gRadio)) {
        core::Log(L"app: network panel create failed");
    }
    if (!gBluetoothPanel.Create(gDevice, instance, gBluetooth)) {
        core::Log(L"app: bluetooth panel create failed");
    }
    if (!gControlCenter.Create(gDevice, instance, gAudio, gRadio, gBluetooth, gNotifications,
                            gToast, gBrightness)) {
        core::Log(L"app: control center create failed");
    }
    gControlCenter.SetModuleFilter([](bruma::core::ControlId id) {
        using bruma::core::ControlId;
        const char* key = id == ControlId::Wifi        ? "cc.wifi"
                          : id == ControlId::Bluetooth ? "cc.bluetooth"
                          : id == ControlId::DarkMode  ? "cc.dark_mode"
                          : id == ControlId::Mic       ? "cc.mic"
                          : id == ControlId::Quiet     ? "cc.quiet"
                          : id == ControlId::Brightness ? "cc.brightness"
                                                        : "cc.volume";
        return gSettings.Bool(key);
    });
    if (!gToast.Create(gDevice, instance)) core::Log(L"app: toast banner create failed");
    if (!gBarTip.Create(gDevice, instance)) core::Log(L"app: tooltip create failed");
    gToast.SetQuietHandler([](bool quiet) {
        gToastSuppressor.MuteSound(quiet);
        gSettings.SetBool("quiet", quiet);
    });
    // Do Not Disturb survives a restart. Set after the handler so the sound is
    // muted again too, not only the banner.
    if (gSettings.Bool("quiet")) gToast.SetQuiet(true);
    // Like Windows' own banner: a click opens the app that sent it and the
    // notification is handled, so it leaves the history too.
    gToast.SetClickHandler([](const core::NotificationEntry& entry) {
        platform::ActivateApp(entry.aumid);
        gNotifications.Dismiss(entry.id);
    });
    gPanels.Register(Slot::Settings, gControlCenter);
    // A tile's chevron hands over to that slot's own panel, anchored to its icon.
    gControlCenter.SetDetailHandler([](Slot slot) {
        HWND bar = gBarWindow;
        UINT dpi = GetDpiForWindow(bar);
        if (dpi == 0) dpi = 96;
        RECT barRect{};
        GetWindowRect(bar, &barRect);
        gPanels.Show(slot, static_cast<float>(dpi), IconRectPx(bar, dpi, slot), barRect);
    });
    gBarMenu.Create(instance, gDevice, true); // the tight density, like the explorer's menus
    gPanels.Register(Slot::Power, gPowerPanel);
    gPanels.Register(Slot::Input, gInputPanel);
    gPanels.Register(Slot::Volume, gVolumePopover);
    gPanels.Register(Slot::Network, gNetworkPanel);
    gPanels.Register(Slot::Bluetooth, gBluetoothPanel);

    if (!gTrayPanel.Create(gDevice, instance)) core::Log(L"app: tray panel create failed");
    gTrayChoices = core::TrayChoices::Parse(gSettings.Text("tray.shown"));
    gTrayPanel.SetProvider([] {
        std::vector<shell::TrayPanelEntry> entries;
        for (const core::TrayIcon& icon : gTray.Registry().Icons()) {
            if (icon.hidden || !icon.icon) continue;
            shell::TrayPanelEntry entry;
            entry.id = icon.id;
            entry.icon = reinterpret_cast<HICON>(icon.icon);
            entry.label = gTray.Name(icon);
            entry.onBar = gTrayChoices.Shown(gTray.StableName(icon));
            entries.push_back(entry);
        }
        return entries;
    });
    gTrayPanel.SetClickHandler(
        [](const core::TrayId& id, UINT button) { ClickTrayIcon(id, button); });
    gTrayPanel.SetToggleHandler([](const core::TrayId& id) {
        const core::TrayIcon* icon = gTray.Registry().Find(id);
        if (!icon) return;
        const std::string name = gTray.StableName(*icon);
        gTrayChoices.SetShown(name, !gTrayChoices.Shown(name));
        gSettings.Set("tray.shown", gTrayChoices.Serialize());
        if (SyncTray()) Paint(gBarWindow);
    });
    gPanels.Register(Slot::Tray, gTrayPanel);

    if (!gBatteryPanel.Create(gDevice, instance, gBattery)) {
        core::Log(L"app: battery panel create failed");
    }
    gPanels.Register(Slot::Battery, gBatteryPanel);

    if (!gCalendarPanel.Create(gDevice, instance)) {
        core::Log(L"app: calendar panel create failed");
    }
    gPanels.Register(Slot::Clock, gCalendarPanel);

    if (!gAppMenuPanel.Create(gDevice, instance, gForeground)) {
        core::Log(L"app: app menu create failed");
    }
    gPanels.Register(Slot::App, gAppMenuPanel);

    if (!gAccountPanel.Create(gDevice, instance, gAccount)) {
        core::Log(L"app: account panel create failed");
    }
    gPanels.Register(Slot::Avatar, gAccountPanel);

    if (!gIslandPanel.Create(gDevice, instance) ||
        !gMediaPage.Create(gIslandPanel.Factory(), gMedia, gLyrics, gSpectrum, gSpotify) ||
        !gTimerPage.Create(gIslandPanel.Factory(), gTimers) ||
        !gWeatherPage.Create(gIslandPanel.Factory(), gWeather) ||
        !gClipboardPage.Create(gIslandPanel.Factory(), gClipboardHistory) ||
        !gWallpaperPage.Create(gIslandPanel.Factory(), gWallpapers)) {
        core::Log(L"app: island panel create failed");
    }
    ApplyIslandOptions();
    gPanels.Register(Slot::Island, gIslandPanel);

    // Only the length is logged: what was copied stays out of the log.
    if (!gClipboardWatcher.Start(instance, [](const std::wstring& text) {
            if (gClipboardHistory.Add(text)) {
                core::Log(L"clipboard: kept %zu characters", text.size());
                const std::wstring glance = core::ClipboardGlance(text);
                if (!glance.empty() && SetNoticeIf("notice.clipboard", {ui::theme::glyph::Clipboard, Tr(L"Copied"), glance})) gNoticeFresh = true;
            }
        })) {
        core::Log(L"app: clipboard watcher failed");
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass)) return 1;

    const RECT monitor = platform::MonitorRect(nullptr);
    const int height =
        MulDiv(static_cast<int>(kWindowHeightDip), static_cast<int>(GetDpiForSystem()), 96);

    // The bar takes the foreground on a click: a panel can only be moved to the
    // foreground by the process that already owns it, and this click is what
    // gives that ownership. Windows refuses SetForegroundWindow otherwise, and
    // the panel is shown as a background window and closes on its own
    // deactivation before it is ever visible.
    HWND hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP, kClassName, L"Bruma",
        WS_POPUP, monitor.left, monitor.top, monitor.right - monitor.left, height, nullptr,
        nullptr, instance, nullptr);
    if (!hwnd) {
        core::Log(L"app: CreateWindowExW failed");
        return 1;
    }

    gBarWindow = hwnd;
    ApplyMaximizedMargin(hwnd);
    gBar.SetLeftItems(gSettings.Bool("bar.app_name"), gSettings.Bool("bar.desktop_dots"));
    gBar.SetSystemIcons(BarIcons(), BarIconGap());
    gBar.SetIslandEnabled(gSettings.Bool("island.enabled"));
    gBar.SetNoticeSeconds(gSettings.Int("notice.seconds"));
    gSettings.Subscribe([hwnd](const std::string& key) {
        if (key == "appearance.theme") {
            ApplyTheme(hwnd);
            gSettingsWindow.Repaint();
        }
        if (key == "explorer.enabled" || key == "*") PostMessageW(hwnd, kWmApplyExplorer, 0, 0); // the hook needs the UI thread
        if (key == "bar.enabled") PostMessageW(hwnd, kWmApplyBar, 0, 0); // the listener may run on the settings thread
        if (key == "dock.enabled") PostMessageW(hwnd, kWmApplyDock, 0, 0); // the listener may run on the settings thread
        if (key == "dock.size" || key == "dock.running_apps" || key == "dock.trash" || key == "dock.separator" || key == "dock.uniform_icons") gDock.Reload();
        if (key == "explorer.enabled" || key == "settings.win_i" || key == "spotlight.win_key" || key == "spotlight.enabled" ||
            key == "spotlight.hotkey" || key == "snip.intercept" ||
            key == "*") {
            PostMessageW(hwnd, kWmApplyHotkeys, 0, 0); // the listener may run on the settings thread
        }
        if (key == "updates.check" || key == "*") gUpdates.SetAutomatic(gSettings.Bool("updates.check"));
        if (key == "startup.run") std::thread([on = gSettings.Bool("startup.run")] { platform::SetStartWithSystem(on); }).detach();
        if (key == "explorer.view") gExplorer.SetDefaultView(gSettings.Text("explorer.view"));
        if (key == "explorer.restore_session" || key == "explorer.start_at" || key == "*") {
            gExplorer.SetStartup(gSettings.Bool("explorer.restore_session"), gSettings.Text("explorer.start_at") == "thispc");
        }
        if (key == "snip.save" || key == "snip.thumbnail" || key == "snip.clipboard" || key == "*") {
            gSnip.SetOptions(gSettings.Bool("snip.save"), gSettings.Bool("snip.thumbnail"), gSettings.Bool("snip.clipboard"));
        }
        if (key == "snip.folder" || key == "*") platform::SetScreenshotsFolder(core::Utf8ToWide(gSettings.Text("snip.folder")));
        if (key == "island.enabled" && gBar.SetIslandEnabled(gSettings.Bool("island.enabled"))) Paint(hwnd);
        if (key == "notice.seconds") gBar.SetNoticeSeconds(gSettings.Int("notice.seconds"));
        if (key == "bar.icons" || key == "bar.spacing") {
            if (gBar.SetSystemIcons(BarIcons(), BarIconGap())) Paint(hwnd);
        }
        if (key == "bar.maximized_margin") ApplyMaximizedMargin(hwnd);
        if (key == "appearance.accent" || key == "appearance.corners" || key == "appearance.surfaces") ApplyTheme(hwnd);
        if (key == "bar.app_name" || key == "bar.desktop_dots") {
            if (gBar.SetLeftItems(gSettings.Bool("bar.app_name"), gSettings.Bool("bar.desktop_dots"))) Paint(hwnd);
        }
        if (key == "spotlight.calculator" || key == "spotlight.web") {
            gSpotlight.SetSources(gSettings.Bool("spotlight.calculator"), gSettings.Bool("spotlight.web"));
        }
        if (key == "lyrics.button") gMediaPage.SetLyricsButton(gLyricsOn && gSettings.Bool("lyrics.button"));
        if (key == "mic.dot" || key == "lyrics" || key == "lyrics.offset" || key == "weather" || key.rfind("island.", 0) == 0 || key == "*") {
            PostMessageW(hwnd, kWmApplyIsland, 0, 0); // the listener may run on the settings thread
        }
        if (key == "language") {
            platform::ApplyLanguage(gSettings.Text("language"));
            Paint(hwnd);
            gSettingsWindow.Repaint();
            bruma::platform::InvalidateOwnWindows();
        }
    });
    ApplyBar(hwnd);
    SetTimer(hwnd, kTimerId, kTimerMs, nullptr);
    // Win+Shift+S is taken from Windows for the screenshot tool; `snip.intercept=0` gives it back.
    gPicker.Start(instance);
    gSpotlight.SetUpdates(&gUpdates);
    gSpotlight.SetOpenFiles([] { OpenInExplorer(); });
    gExplorer.SetDefaultView(gSettings.Text("explorer.view"));
    gExplorer.SetStartup(gSettings.Bool("explorer.restore_session"), gSettings.Text("explorer.start_at") == "thispc");
    platform::SetScreenshotsFolder(core::Utf8ToWide(gSettings.Text("snip.folder")));
    gSpotlight.SetSources(gSettings.Bool("spotlight.calculator"), gSettings.Bool("spotlight.web"));
    gSpotlight.Start(instance);
    gExplorer.Start(instance);
    // Folders other programs open in Windows Explorer ("Show in folder") and the Open and Save dialogs open here
    // instead; `explorer.enabled=0` leaves them to Windows.
    ApplyExplorer();
    // Re-register the task on each start so it follows the exe if Bruma was moved or updated.
    if (gSettings.Bool("startup.run")) std::thread([] { platform::SetStartWithSystem(true); }).detach();
    gUpdates.SetAutomatic(gSettings.Bool("updates.check")); // a manual check works with it off
    gUpdates.Start();
    gSnip.SetOptions(gSettings.Bool("snip.save"), gSettings.Bool("snip.thumbnail"), gSettings.Bool("snip.clipboard"));
    gSnipHotkey = gSnip.Start(instance);
    gSettingsWindow.SetUpdates(&gUpdates);
    gSettingsWindow.SetReportHandler([] { SendReport(false); });
    gSettingsWindow.SetTourHandler([] { gTourWindow.Open(); });
    gSettingsWindow.SetCloseHandler([](bool restart) { PostMessageW(gBarWindow, kWmCloseApp, restart, 0); });
    gSettingsWindow.SetFolderChooser([](const std::wstring& start, HWND owner) -> std::wstring {
        core::ChooseRequest request;
        request.kind = core::ChooseKind::Folder;
        request.title = Tr(L"Screenshots folder");
        request.startDir = start;
        request.owner = reinterpret_cast<unsigned long long>(owner);
        const std::vector<std::wstring> picked = gExplorer.Choose(request);
        return picked.empty() ? std::wstring() : picked.front();
    });
    if (platform::HasNewCrash()) {
        core::NotificationEntry entry;
        entry.app = L"Bruma";
        entry.title = Tr(L"Bruma closed unexpectedly");
        entry.body = Tr(L"Click to report the problem");
        gToast.Announce(entry, [] { SendReport(true); });
    }
    if (!gSettingsWindow.Start(instance, gDevice, gSettings)) core::Log(L"app: settings window start failed");
    if (!gTourWindow.Start(instance, gDevice, gSettings)) core::Log(L"app: tour window start failed");
    // `--tour` opens the tour on any install. An existing install that never had the tour is marked as done
    // without showing it, so updating Bruma does not start with a wizard.
    const bool tourDone = gSettings.Bool("tour.done");
    if (core::ShouldOpenTour(tourDone, freshInstall, commandLine && wcsstr(commandLine, L"--tour"))) gTourWindow.Open();
    else if (!tourDone) gSettings.ChangeBool("tour.done", true);
    // Win tap -> Spotlight, Win+E -> the file explorer, Win+I -> these settings, Win+Shift+S -> the snip
    // tool; each switch (`spotlight.win_key`, `explorer.enabled`, `settings.win_i`, `snip.intercept`) gives
    // its shortcut back to Windows, and takes effect at once.
    ApplyHotkeys(hwnd);
    // Last: apps that were already running are told to send their icons again, and
    // the bar must be there to receive them.
    if (!gTray.Start(instance, [] { gTrayDirty = true; })) core::Log(L"app: tray start failed");

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    bruma::platform::RemoveFolderVerb(); // the folder handler Bruma replaced goes back while Bruma is not there
    // Hands every icon back to the Windows taskbar.
    gWallpapers.Stop();
    gHotkeys.Stop();
    gSnip.Stop();
    gPicker.Stop();
    gExplorer.Stop();
    gSettingsWindow.Stop();
    gTourWindow.Stop();
    gSpotlight.Stop();
    gUpdates.Stop();
    gSpectrum.Stop();
    gSpotify.Stop();
    gTray.Stop();
    gNetwork.Shutdown();
    // Release the watcher before the apartment goes away.
    gBluetooth.Shutdown();
    gRadio.Shutdown();
    gNotifications.Shutdown();
    gBrightness.Shutdown();
    // Puts Windows' banners back; it must not be skipped on a normal exit.
    gToastSuppressor.Shutdown();
    gDock.Stop();
    gWindowsTaskbar.Shutdown();
    CoUninitialize();
    return 0;
}

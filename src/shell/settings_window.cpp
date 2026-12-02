#include "shell/settings_window.h"

#include <d2d1_3.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <atomic>
#include <cstring>
#include <thread>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

#include "bruma_version.h"
#include "core/chord_text.h"
#include "core/i18n.h"
#include "core/release_info.h"
#include "core/log.h"
#include "core/system_icons.h"
#include "platform/dialog_hook.h"
#include "platform/focus.h"
#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/settings_store.h"
#include "platform/update_check.h"
#include "shell/popup_menu.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

namespace th = ui::theme;
using core::i18n::Tr;
using core::i18n::TrMark;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kClassName[] = L"BrumaSettingsWindow";
constexpr float kWidth = 780.0f;
constexpr float kHeight = 700.0f;
constexpr float kCaption = 44.0f; // the strip that drags the window; it holds the minimise and close buttons
constexpr UINT kWmCheckFocus = WM_APP + 1;
constexpr UINT kWmFolderChosen = WM_APP + 2; // the screenshots folder was set from another thread: show it
constexpr UINT_PTR kFocusTimer = 1;
constexpr UINT_PTR kUpdateTimer = 2; // looks at whether the update check has news, while the window is open
constexpr float kUpdateTop = 64.0f;   // the card's title line, buttons included
constexpr float kNotesMax = 260.0f;   // the changelog box never grows past this; the rest is clipped
constexpr float kCloseSize = 28.0f; // the close button: small, in the corner
constexpr float kSidebar = 200.0f;
constexpr float kPad = 28.0f;
constexpr float kRowHeight = 50.0f;
constexpr float kItemHeight = 36.0f;
// The bar's row: the preview, a heading, then one line per icon.
constexpr float kBarListTop = 130.0f;
constexpr float kBarLine = 36.0f;
constexpr float kBarRowHeight = kBarListTop + static_cast<float>(core::kSystemItemCount) * kBarLine + 12.0f;

// Slider: an integer setting between `min` and `max`. Bar: the bar's preview with the list of right-pill icons.
// Preview: a live sketch of the page's piece (`key` is "cc", "island" or "dock").
enum class Kind { Toggle, Choice, Button, Note, Slider, Bar, Updates, Hotkey, Preview };

// The bar's right-pill icons, by the item index of core/system_icons.h.
const wchar_t* const kIconLabels[core::kSystemItemCount] = {
    TrMark(L"Volume"),         TrMark(L"Network"), TrMark(L"Microphone"),   TrMark(L"Bluetooth"),
    TrMark(L"Control Center"), TrMark(L"Battery"), TrMark(L"Keyboard layout"), TrMark(L"Color picker")};

// What each right-pill icon looks like in the preview (the bar draws the battery itself, so it has a stand-in).
const wchar_t* const kIconGlyphs[core::kSystemItemCount] = {
    th::glyph::Volume,   th::glyph::Wifi,    th::glyph::Microphone, th::glyph::Bluetooth,
    th::glyph::Settings, L"",          th::glyph::Keyboard,   th::glyph::Eyedropper};

struct Choice {
    std::string value;
    std::wstring label; // already translated when the list is built
};

// One line of a page. `label` and `hint` are TrMark'd keys, translated where they are drawn.
struct Row {
    Kind kind;
    const wchar_t* label;
    const char* key = "";                  // the setting, for Toggle and Choice
    const wchar_t* hint = L"";             // a dim second line
    std::function<std::vector<Choice>()> choices; // Choice only
    std::function<void()> action;          // Button only
    int min = 0, max = 0;                  // Slider only
    const wchar_t* unit = L"";             // Slider only: a TrMark'd word after the value ("{0} px" is not needed: plain "px")
    const wchar_t* button = L"";           // Button only: its caption, "Restore" when empty
    float height = 0.0f;                   // 0 is the usual row; the bar editor is taller
    const char* needs = "";                // a Toggle setting that must be on, or the row is dimmed and does nothing
    const char* unless = "";               // a Toggle setting that must be off, or the row is dimmed and does nothing
    const char* resets = "";               // Button only: a Text setting; while it is not empty, a button beside this one clears it
};

struct Page {
    const wchar_t* title;
    const wchar_t* glyph;
    std::vector<Row> rows;
};

} // namespace

struct SettingsWindow::Impl {
    gfx::Device* device = nullptr;
    platform::SettingsStore* settings = nullptr;
    HWND hwnd = nullptr;
    gfx::Surface surface;
    PopupMenu menu;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> body, fine, title, icon, notesText;
    platform::UpdateChecker* updates = nullptr;
    platform::UpdateStatus status; // a snapshot taken when the window is drawn
    std::function<void()> onReport;
    std::function<void()> onTour;
    std::function<void(bool)> onClose;
    std::function<std::wstring(const std::wstring&, HWND)> chooseFolder;
    std::atomic<bool> choosing{false}; // the chooser is open: Settings stays up, disabled, behind it
    unsigned seenRevision = 0;
    std::wstring updateNote;       // what went wrong starting the installer
    std::wstring NotesText() const {
        std::wstring text;
        for (const std::wstring& line : core::ReleaseNoteLines(status.release.notes)) text += (text.empty() ? L"" : L"\n") + line;
        return text;
    }
    float NotesHeight() const;
    std::vector<Page> pages;
    int page = 0;
    int hoverPage = -1;
    int hoverRow = -1;
    float scroll = 0.0f; // DIPs the rows are moved up; the wheel changes it, a page change resets it
    float maxScroll = 0.0f;

    // part: 1 show or hide the icon in `slot`, 2 grab the icon in `slot` to drag it, 3 the slider's track,
    // 4 "Check now", 5 "Update" (the Updates card)
    struct Hit {
        D2D1_RECT_F rect;
        int row;
        int part = 0;
        int slot = 0;
    };
    std::vector<Hit> hits;
    std::vector<D2D1_RECT_F> items;

    D2D1_RECT_F closeRect{};
    bool closeHover = false;
    bool tracking = false;
    // A press that is held: a slider being set, or an icon of the bar editor being dragged.
    enum class Drag { None, Slider, Icon } drag = Drag::None;
    int dragRow = -1;
    D2D1_RECT_F dragTrack{};
    int dragSlot = -1;      // the icon: its place in the shown list
    float dragY = 0.0f;     // where the pointer is, in DIPs
    float dragGrab = 0.0f;  // how far under the top of its line the pointer took it
    float dragStartY = 0.0f;
    bool dragMoved = false;

    void BuildPages();
    void BrowseScreenshotsFolder();
    std::wstring screenshotsHint; // the current folder, shown under its row
    float Dpi() const { return GetDpiForWindow(hwnd) / 96.0f * 96.0f; }
    void Paint();
    void Click(float x, float y);
    void Activate(int row, const D2D1_RECT_F& rect, int part = 0, int slot = 0);
    float RowHeight(const Row& row) const {
        if (row.kind == Kind::Updates) return status.available ? kUpdateTop + 28.0f + NotesHeight() + 18.0f : kUpdateTop + 4.0f;
        return row.height > 0.0f ? row.height : kRowHeight;
    }
    bool Enabled(const Row& row) const {
        return (!row.needs[0] || settings->Bool(row.needs)) && (!row.unless[0] || !settings->Bool(row.unless));
    }
    void CaptureKey(WPARAM vk);
    int captureRow = -1;       // the Hotkey row waiting for a key press, or -1
    std::wstring captureNote;  // why the last combination was refused
    void PaintUpdates(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& r, int rowIndex);
    void PaintPagePreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const std::string& which, const D2D1_RECT_F& r);
    void PaintBarEditor(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& r, int rowIndex);
    int DragTarget(float listTop, size_t shownCount) const;
    void BeginPress(float x, float y);
    void MovePress(float x, float y);
    void EndPress();
    std::vector<int> ShownIcons() const;
    bool Format(ComPtr<IDWriteTextFormat>& out, const wchar_t* font, float size, DWRITE_FONT_WEIGHT weight);
    void Text(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* f, const std::wstring& s, const D2D1_RECT_F& r,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
};

std::vector<int> SettingsWindow::Impl::ShownIcons() const {
    std::vector<int> shown = core::ParseSystemIcons(settings->Text("bar.icons"));
    return shown.empty() ? core::ParseSystemIcons(core::DefaultSystemIcons()) : shown;
}

std::wstring FromUtf8(const std::string& utf8) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    std::wstring out(n > 1 ? n - 1 : 0, L' ');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), n);
    return out;
}

std::string ToUtf8(const std::wstring& wide) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string out(n > 1 ? n - 1 : 0, ' ');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

// Asks for a folder with the common dialog, which is Bruma's own explorer when that is what Open and Save use.
void SettingsWindow::Impl::BrowseScreenshotsFolder() {
    if (chooseFolder) {
        if (choosing.exchange(true)) return;
        EnableWindow(hwnd, FALSE); // Settings and the chooser act as one window: nothing here works until it closes
        std::thread([this, window = hwnd] {
            const std::wstring chosen = chooseFolder(FromUtf8(settings->Text("snip.folder")), window);
            if (!chosen.empty()) settings->Set("snip.folder", ToUtf8(chosen));
            choosing = false;
            PostMessageW(window, kWmFolderChosen, 0, 0);
        }).detach();
        return;
    }
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.GetAddressOf())))) return;
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    dialog->SetTitle(Tr(L"Screenshots folder"));
    if (FAILED(dialog->Show(hwnd))) return; // cancelled
    ComPtr<IShellItem> item;
    PWSTR path = nullptr;
    if (FAILED(dialog->GetResult(item.GetAddressOf())) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return;
    const std::string utf8 = ToUtf8(path);
    CoTaskMemFree(path);
    if (utf8.empty()) return;
    settings->Set("snip.folder", utf8);
    BuildPages();
    Paint();
}

void SettingsWindow::Impl::BuildPages() {
    const std::string folder = settings->Text("snip.folder");
    screenshotsHint = folder.empty() ? Tr(L"The Screenshots folder in Pictures, like Windows") : FromUtf8(folder);
    const auto languages = [] {
        std::vector<Choice> out{{"system", Tr(L"Use the system language")}};
        for (const core::i18n::Language& language : core::i18n::Languages()) {
            std::string code;
            for (wchar_t ch : std::wstring(language.code)) code += static_cast<char>(ch);
            out.push_back({code, language.nativeName});
        }
        return out;
    };
    const auto spacings = [] {
        return std::vector<Choice>{{"compact", Tr(L"Compact")}, {"normal", Tr(L"Normal")}, {"wide", Tr(L"Wide")}};
    };
    const auto noticeTimes = [] {
        std::vector<Choice> out;
        for (const int seconds : {2, 3, 5, 8}) out.push_back({std::to_string(seconds), core::i18n::TrN(seconds, L"{0} second|{0} seconds")});
        return out;
    };
    const auto explorerViews = [] {
        return std::vector<Choice>{{"details", Tr(L"Details")}, {"icons", Tr(L"Icons")}, {"large", Tr(L"Large icons")},
                                   {"xl", Tr(L"Extra large")}, {"carousel", Tr(L"Carousel")}};
    };
    const auto startPlaces = [] {
        return std::vector<Choice>{{"home", Tr(L"Home")}, {"thispc", Tr(L"This PC")}};
    };
    const auto dialogScopes = [] {
        return std::vector<Choice>{{"listed", Tr(L"Only the listed ones")}, {"all", Tr(L"Every program")}};
    };
    const auto themes = [] {
        return std::vector<Choice>{{"system", Tr(L"Use the system setting")}, {"light", Tr(L"Light")}, {"dark", Tr(L"Dark")}};
    };
    const auto accents = [] {
        return std::vector<Choice>{{"default", Tr(L"Default")}, {"blue", Tr(L"Blue")}, {"violet", Tr(L"Violet")},
                                   {"green", Tr(L"Green")},     {"orange", Tr(L"Orange")}, {"rose", Tr(L"Rose")},
                                   {"windows", Tr(L"Match Windows")}};
    };
    const auto corners = [] {
        return std::vector<Choice>{{"sharp", Tr(L"Sharper")}, {"normal", Tr(L"Normal")}, {"round", Tr(L"Rounder")}};
    };
    const auto surfaces = [] {
        return std::vector<Choice>{{"solid", Tr(L"Solid")}, {"soft", Tr(L"Slightly see-through")}, {"glass", Tr(L"See-through")}};
    };
    // Who made it and which version this is; the row buttons open the project's pages.
    static const std::wstring version(BRUMA_VERSION, BRUMA_VERSION + std::strlen(BRUMA_VERSION));
    const auto openPage = [](const wchar_t* url) { ShellExecuteW(nullptr, L"open", url, nullptr, nullptr, SW_SHOWNORMAL); };
    platform::SettingsStore* store = settings;
    pages = {
        {TrMark(L"General"), L"",
         {{Kind::Choice, TrMark(L"Language"), "language", L"", languages},
          {Kind::Toggle, TrMark(L"Start Bruma with the system"), "startup.run", L""},
          {Kind::Toggle, TrMark(L"Open these settings with Win+I"), "settings.win_i", L""},
          {Kind::Button, TrMark(L"Restart Bruma"), "", TrMark(L"Closes and opens it again, keeping your settings"), {},
           [this] { if (onClose) onClose(true); }, 0, 0, L"", TrMark(L"Restart")},
          {Kind::Button, TrMark(L"Quit Bruma"), "", TrMark(L"Closes the bar, the dock and everything else it runs"), {},
           [this] { if (onClose) onClose(false); }, 0, 0, L"", TrMark(L"Quit")},
          {Kind::Button, TrMark(L"Restore default settings"), "", TrMark(L"Your pins and tray choices stay"), {},
           [store] { store->Reset(); }},
          {Kind::Button, TrMark(L"Show the tour"), "", TrMark(L"Walk through the main options again"), {},
           [this] { if (onTour) onTour(); }, 0, 0, L"", TrMark(L"Open")},
          {Kind::Button, TrMark(L"Report a problem"), "", TrMark(L"Gathers your log and any crash report, then opens GitHub"), {},
           [this] { if (onReport) onReport(); }, 0, 0, L"", TrMark(L"Report")},
          {Kind::Button, TrMark(L"Version"), "", version.c_str(), {},
           [openPage] { openPage(L"https://github.com/DavidRaveloU/Bruma/releases"); }, 0, 0, L"", TrMark(L"Release notes")},
          {Kind::Button, TrMark(L"Created by"), "", L"DavidRaveloU", {},
           [openPage] { openPage(L"https://github.com/DavidRaveloU"); }, 0, 0, L"", TrMark(L"GitHub")},
          {Kind::Button, TrMark(L"License"), "", L"PolyForm Noncommercial 1.0.0", {},
           [openPage] { openPage(L"https://github.com/DavidRaveloU/Bruma/blob/main/LICENSE"); }, 0, 0, L"", TrMark(L"View")}}},
        {TrMark(L"Appearance"), L"",
         {{Kind::Choice, TrMark(L"Theme"), "appearance.theme", L"", themes},
          {Kind::Choice, TrMark(L"Accent colour"), "appearance.accent", L"", accents},
          {Kind::Choice, TrMark(L"Corners"), "appearance.corners", L"", corners},
          {Kind::Choice, TrMark(L"Bar and panels"), "appearance.surfaces", L"", surfaces}}},
        {TrMark(L"Bar"), L"",
         {{Kind::Toggle, TrMark(L"Show the bar"), "bar.enabled"},
          {Kind::Bar, L"", "", L"", {}, {}, 0, 0, L"", L"", kBarRowHeight},
          {Kind::Choice, TrMark(L"Space between the icons on the right"), "bar.spacing", L"", spacings},
          {Kind::Toggle, TrMark(L"Keep the bar's side margins on maximised windows"), "bar.maximized_margin"},
          {Kind::Toggle, TrMark(L"Show the name of the app in focus"), "bar.app_name"},
          {Kind::Toggle, TrMark(L"Show the virtual desktop dots"), "bar.desktop_dots"}}},
        {TrMark(L"Control Center"), L"",
         {{Kind::Preview, L"", "cc", L"", {}, {}, 0, 0, L"", L"", 150.0f},
          {Kind::Toggle, TrMark(L"Control Center: Wi-Fi"), "cc.wifi"},
          {Kind::Toggle, TrMark(L"Control Center: Bluetooth"), "cc.bluetooth"},
          {Kind::Toggle, TrMark(L"Control Center: Dark mode"), "cc.dark_mode"},
          {Kind::Toggle, TrMark(L"Control Center: Microphone"), "cc.mic"},
          {Kind::Toggle, TrMark(L"Control Center: Do Not Disturb"), "cc.quiet"},
          {Kind::Toggle, TrMark(L"Control Center: Brightness"), "cc.brightness"},
          {Kind::Toggle, TrMark(L"Control Center: Volume"), "cc.volume"}}},
        {TrMark(L"Island"), L"",
         {{Kind::Preview, L"", "island", L"", {}, {}, 0, 0, L"", L"", 146.0f},
          {Kind::Toggle, TrMark(L"Show the island"), "island.enabled", TrMark(L"The centre of the bar stays empty when it is off")},
          {Kind::Choice, TrMark(L"How long a notice stays"), "notice.seconds", L"", noticeTimes},
          {Kind::Toggle, TrMark(L"Media tab"), "island.media"},
          {Kind::Toggle, TrMark(L"Weather tab"), "island.weather"},
          {Kind::Toggle, TrMark(L"Timers tab"), "island.timers"},
          {Kind::Toggle, TrMark(L"Clipboard tab"), "island.clipboard"},
          {Kind::Toggle, TrMark(L"Wallpaper tab"), "island.wallpaper"},
          {Kind::Toggle, TrMark(L"Lyrics"), "lyrics"},
          {Kind::Toggle, TrMark(L"Lyrics line in the bar"), "lyrics.bar"},
          {Kind::Toggle, TrMark(L"Lyrics button on the Media tab"), "lyrics.button"},
          {Kind::Toggle, TrMark(L"Microphone indicator"), "mic.dot"},
          {Kind::Toggle, TrMark(L"Weather"), "weather"},
          {Kind::Toggle, TrMark(L"Notice when something is copied"), "notice.clipboard"},
          {Kind::Toggle, TrMark(L"Notice when a drive is connected or removed"), "notice.drives"},
          {Kind::Toggle, TrMark(L"Notice when a Bluetooth device connects"), "notice.bluetooth"}}},
        {TrMark(L"Dock"), L"",
         {{Kind::Preview, L"", "dock", L"", {}, {}, 0, 0, L"", L"", 118.0f},
          {Kind::Toggle, TrMark(L"Show the dock"), "dock.enabled"},
          {Kind::Slider, TrMark(L"Icon size"), "dock.size", L"", {}, {}, 32, 72, L"px"},
          {Kind::Toggle, TrMark(L"Magnify icons under the pointer"), "dock.magnify"},
          {Kind::Slider, TrMark(L"Magnify strength"), "dock.magnify_amount", L"", {}, {}, 110, 180, L"%", L"", 0.0f, "dock.magnify"},
          {Kind::Toggle, TrMark(L"Show the Recycle Bin"), "dock.trash"},
          {Kind::Toggle, TrMark(L"Separate pinned apps from the others"), "dock.separator"},
          {Kind::Toggle, TrMark(L"Lock the order of the icons"), "dock.lock_drag", TrMark(L"Drag a pinned icon to move it")},
          {Kind::Toggle, TrMark(L"Show apps that are open but not pinned"), "dock.running_apps"},
          {Kind::Toggle, TrMark(L"Show window previews"), "dock.previews"}}},
        {TrMark(L"Spotlight"), L"",
         {{Kind::Toggle, TrMark(L"Enable Spotlight"), "spotlight.enabled"},
          {Kind::Toggle, TrMark(L"Open with the Windows key"), "spotlight.win_key", TrMark(L"Replaces Windows Search"), {}, {}, 0, 0, L"", L"", 0.0f, "spotlight.enabled"},
          {Kind::Hotkey, TrMark(L"Shortcut"), "spotlight.hotkey", L"", {}, {}, 0, 0, L"", L"", 0.0f, "spotlight.enabled", "spotlight.win_key"},
          {Kind::Toggle, TrMark(L"Answer calculations"), "spotlight.calculator", L"", {}, {}, 0, 0, L"", L"", 0.0f, "spotlight.enabled"},
          {Kind::Toggle, TrMark(L"Offer to search the web"), "spotlight.web", L"", {}, {}, 0, 0, L"", L"", 0.0f, "spotlight.enabled"}}},
        {TrMark(L"Files"), L"",
         {{Kind::Toggle, TrMark(L"Open the file explorer with Win+E"), "explorer.win_e", L""},
          {Kind::Toggle, TrMark(L"Show in folder opens the file explorer"), "explorer.take_folders", L""},
          {Kind::Choice, TrMark(L"New windows and tabs open as"), "explorer.view", L"", explorerViews},
          {Kind::Toggle, TrMark(L"Reopen where I left off"), "explorer.restore_session", TrMark(L"Off starts a fresh window each time")},
          {Kind::Choice, TrMark(L"A fresh window opens on"), "explorer.start_at", L"", startPlaces, {}, 0, 0, L"", L"", 0.0f, "", "explorer.restore_session"},
          {Kind::Toggle, TrMark(L"Use Bruma's explorer in Open and Save dialogs"), "explorer.dialogs", TrMark(L"Hold Shift on a dialog for the system one")},
          {Kind::Choice, TrMark(L"Programs that use it"), "explorer.dialog_scope", L"", dialogScopes},
          {Kind::Button, TrMark(L"List of programs"), "", TrMark(L"One program per line; a leading minus leaves one out"), {},
           [] { ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + platform::EnsureDialogProgramList() + L"\"").c_str(), nullptr, SW_SHOWNORMAL); },
           0, 0, L"", TrMark(L"Edit")}}},
        {TrMark(L"Screenshots"), L"",
         {{Kind::Toggle, TrMark(L"Take Win+Shift+S"), "snip.intercept", L""},
          {Kind::Toggle, TrMark(L"Copy screenshots to the clipboard"), "snip.clipboard", L""},
          {Kind::Toggle, TrMark(L"Save screenshots to a file"), "snip.save", L""},
          {Kind::Button, TrMark(L"Screenshots folder"), "", screenshotsHint.c_str(), {}, [this] { BrowseScreenshotsFolder(); }, 0, 0, L"", TrMark(L"Browse"),
           0.0f, "", "", "snip.folder"},
          {Kind::Toggle, TrMark(L"Show a thumbnail after a screenshot"), "snip.thumbnail", L""}}},
        {TrMark(L"Updates"), L"\uE895",
         {{Kind::Toggle, TrMark(L"Check for updates automatically"), "updates.check", TrMark(L"Every few hours, and a few minutes after Bruma starts")},
          {Kind::Updates, L""}}},
    };
}

bool SettingsWindow::Impl::Format(ComPtr<IDWriteTextFormat>& out, const wchar_t* font, float size, DWRITE_FONT_WEIGHT weight) {
    if (FAILED(dwrite->CreateTextFormat(font, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                        out.GetAddressOf())))
        return false;
    out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return true;
}

void SettingsWindow::Impl::Text(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* f, const std::wstring& s,
                                const D2D1_RECT_F& r, DWRITE_TEXT_ALIGNMENT align) {
    f->SetTextAlignment(align);
    c->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// What the bar would look like with these settings: the left of it, the island in the middle and the right pill
// with the icons in `order`. It is a sketch, not a screenshot: the point is to see the order and the spacing change.
void PaintBarPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* icon, IDWriteTextFormat* fine,
                     const platform::SettingsStore& settings, const D2D1_RECT_F& area, const std::vector<int>& order) {
    const auto mix = [](const D2D1_COLOR_F& color, float alpha) { return D2D1::ColorF(color.r, color.g, color.b, alpha); };
    const auto fill = [&](const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color) {
        b->SetColor(color);
        c->FillRoundedRectangle(ui::RoundedRect(r, radius), b);
    };
    const auto glyph = [&](const wchar_t* g, const D2D1_RECT_F& r, const D2D1_COLOR_F& color) {
        b->SetColor(color);
        c->DrawText(g, static_cast<UINT32>(wcslen(g)), icon, r, b);
    };
    fill(area, 10, mix(th::Accent, 0.18f)); // the desktop behind it
    const D2D1_RECT_F bar = D2D1::RectF(area.left + 10, area.top + 11, area.right - 10, area.top + 11 + 34);
    fill(bar, 9, th::BarBg);
    const float cy = (bar.top + bar.bottom) / 2;

    float x = bar.left + 12;
    fill(D2D1::RectF(x, cy - 6, x + 12, cy + 6), 3, th::Accent);
    x += 22;
    if (settings.Bool("bar.app_name")) {
        fill(D2D1::RectF(x, cy - 3, x + 52, cy + 3), 3, mix(th::Text, 0.5f));
        x += 62;
    }
    if (settings.Bool("bar.desktop_dots")) {
        for (int i = 0; i < 3; ++i) {
            b->SetColor(i == 0 ? th::Text : mix(th::Text, 0.3f));
            c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + 3 + i * 9, cy), 2.5f, 2.5f), b);
        }
    }

    const std::string spacing = settings.Text("bar.spacing");
    const float gap = spacing == "compact" ? 5.0f : spacing == "wide" ? 12.0f : 8.0f;
    constexpr float kSlot = 16.0f;
    float right = bar.right - 12;
    glyph(th::glyph::Power, D2D1::RectF(right - kSlot, cy - 8, right, cy + 8), mix(th::Text, 0.55f));
    right -= kSlot + 10;
    const float count = static_cast<float>(order.size());
    const float pillWidth = 16.0f + count * kSlot + std::max(0.0f, count - 1.0f) * gap;
    const D2D1_RECT_F pill = D2D1::RectF(right - pillWidth, cy - 12, right, cy + 12);
    fill(pill, 8, mix(th::Ink, 0.12f));
    float ix = pill.left + 8;
    for (const int item : order) {
        glyph(kIconGlyphs[item], D2D1::RectF(ix, cy - 8, ix + kSlot, cy + 8), th::Text);
        ix += kSlot + gap;
    }
    b->SetColor(mix(th::Text, 0.7f));
    fine->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    c->DrawText(L"12:30", 5, fine, D2D1::RectF(pill.left - 52, bar.top, pill.left - 10, bar.bottom), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);

    // The island sits in the middle of the bar, or as near as the left and right sides leave room.
    if (settings.Bool("island.enabled")) {
        constexpr float kIslandWidth = 76.0f;
        const float room = (pill.left - 60) - (x + 36);
        const float width = std::min(kIslandWidth, std::max(0.0f, room));
        const float mid = std::clamp((bar.left + bar.right) / 2, x + 36 + width / 2, pill.left - 60 - width / 2);
        if (width > 20.0f) {
            fill(D2D1::RectF(mid - width / 2, cy - 10, mid + width / 2, cy + 10), 10, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.85f));
            b->SetColor(mix(th::Ink, 0.22f));
            c->DrawRoundedRectangle(ui::RoundedRect(D2D1::RectF(mid - width / 2 + 0.5f, cy - 9.5f, mid + width / 2 - 0.5f, cy + 9.5f), 9.5f), b, 1.0f);
        }
    }
}

const wchar_t* BarIconLabel(int item) { return kIconLabels[item]; }

namespace {
D2D1_COLOR_F Mix(const D2D1_COLOR_F& color, float alpha) { return D2D1::ColorF(color.r, color.g, color.b, alpha); }

void Fill(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color) {
    b->SetColor(color);
    c->FillRoundedRectangle(ui::RoundedRect(r, radius), b);
}

void PaintOff(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* text, const D2D1_RECT_F& area) {
    const std::wstring off = Tr(L"Off");
    b->SetColor(th::TextDim);
    text->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    c->DrawText(off.c_str(), static_cast<UINT32>(off.size()), text, area, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
} // namespace

// The dock as it would look: the app icons at the chosen size, one grown under the pointer when magnifying. With
// `dots`, the apps that are open get their running dot, and the ones that are not pinned only show when asked for.
void PaintDockPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* text, const platform::SettingsStore& settings,
                      const D2D1_RECT_F& area, float scale, bool dots) {
    if (!settings.Bool("dock.enabled")) {
        PaintOff(c, b, text, area);
        return;
    }
    const float size = static_cast<float>(settings.Int("dock.size")) * scale;
    const float big = settings.Bool("dock.magnify") ? size * (1.0f + (static_cast<float>(settings.Int("dock.magnify_amount")) / 100.0f - 1.0f) * 0.5f) : size;
    const int apps = dots && !settings.Bool("dock.running_apps") ? 3 : 5;
    const bool separator = settings.Bool("dock.separator");
    const bool trash = settings.Bool("dock.trash");
    const float gap = 6.0f;
    const float inner = (static_cast<float>(apps) - 1) * size + big + (static_cast<float>(apps) - 1) * gap + (separator && apps > 3 ? 14.0f : 0.0f) + (trash ? gap + size : 0.0f);
    const float height = big + 12.0f;
    const float left = (area.left + area.right - inner) / 2 - 8;
    const float bottom = area.bottom;
    Fill(c, b, D2D1::RectF(left, bottom - height, left + inner + 16, bottom), 12, th::BarBg);
    b->SetColor(Mix(th::Ink, 0.15f));
    c->DrawRoundedRectangle(ui::RoundedRect(D2D1::RectF(left + 0.5f, bottom - height + 0.5f, left + inner + 15.5f, bottom - 0.5f), 12), b, 1.0f);
    float x = left + 8;
    for (int i = 0; i < apps; ++i) {
        const float s = i == 1 ? big : size;
        Fill(c, b, D2D1::RectF(x, bottom - 6 - s, x + s, bottom - 6), s * 0.28f, i % 2 == 0 ? th::Accent : Mix(th::Ink, 0.45f));
        if (dots && i != 2) {
            b->SetColor(th::Text);
            c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + s / 2, bottom - 3), 1.5f, 1.5f), b);
        }
        x += s + gap;
        if (separator && i == 2 && apps > 3) {
            b->SetColor(Mix(th::Ink, 0.25f));
            c->FillRectangle(D2D1::RectF(x - 1, bottom - 6 - size, x, bottom - 6), b);
            x += 14.0f - gap;
        }
    }
    if (trash) Fill(c, b, D2D1::RectF(x, bottom - 6 - size, x + size, bottom - 6), size * 0.28f, Mix(th::Ink, 0.22f));
}

// The expanded island: its tabs (only the ones that are on) and a line of what is playing.
void PaintIslandPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* text, const platform::SettingsStore& settings,
                        const D2D1_RECT_F& area) {
    if (!settings.Bool("island.enabled")) {
        PaintOff(c, b, text, area);
        return;
    }
    const float mid = (area.left + area.right) / 2;
    const D2D1_RECT_F panel = D2D1::RectF(mid - 170, area.top, mid + 170, area.bottom);
    Fill(c, b, panel, 18, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.88f));
    float x = panel.left + 18;
    int shown = 0;
    for (const char* key : {"island.media", "island.weather", "island.timers", "island.clipboard", "island.wallpaper"}) {
        if (!settings.Bool(key)) continue;
        Fill(c, b, D2D1::RectF(x, panel.top + 10, x + 30, panel.top + 18), 4, shown++ == 0 ? th::Accent : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.28f));
        x += 38;
    }
    Fill(c, b, D2D1::RectF(panel.left + 18, panel.top + 28, panel.left + 150, panel.top + 34), 3, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.7f));
    Fill(c, b, D2D1::RectF(panel.left + 18, panel.top + 40, panel.left + 100, panel.top + 45), 2.5f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.3f));
}

// The Control Center panel: a tile for each switch that is on, then the brightness and volume sliders that are on.
static void PaintControlCenterPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* icon, const platform::SettingsStore& settings,
                                      const D2D1_RECT_F& area) {
    struct Tile { const char* key; const wchar_t* glyph; };
    const Tile tiles[] = {{"cc.wifi", th::glyph::Wifi},       {"cc.bluetooth", th::glyph::Bluetooth}, {"cc.dark_mode", th::glyph::Moon},
                          {"cc.mic", th::glyph::Microphone},  {"cc.quiet", th::glyph::BellOff}};
    const float mid = (area.left + area.right) / 2;
    const D2D1_RECT_F panel = D2D1::RectF(mid - 150, area.top, mid + 150, area.bottom);
    Fill(c, b, panel, 16, th::BarBg);
    b->SetColor(Mix(th::Ink, 0.15f));
    c->DrawRoundedRectangle(ui::RoundedRect(D2D1::RectF(panel.left + 0.5f, panel.top + 0.5f, panel.right - 0.5f, panel.bottom - 0.5f), 16), b, 1.0f);
    float x = panel.left + 14;
    int shown = 0;
    for (const Tile& tile : tiles) {
        if (!settings.Bool(tile.key)) continue;
        const D2D1_RECT_F t = D2D1::RectF(x, panel.top + 12, x + 44, panel.top + 56);
        Fill(c, b, t, 12, shown++ == 0 ? th::Accent : Mix(th::Ink, 0.12f));
        b->SetColor(th::Text);
        c->DrawText(tile.glyph, static_cast<UINT32>(wcslen(tile.glyph)), icon, t, b);
        x += 52;
    }
    float y = panel.top + 70;
    for (const char* key : {"cc.brightness", "cc.volume"}) {
        if (!settings.Bool(key)) continue;
        Fill(c, b, D2D1::RectF(panel.left + 14, y, panel.right - 14, y + 8), 4, Mix(th::Ink, 0.18f));
        Fill(c, b, D2D1::RectF(panel.left + 14, y, panel.left + 14 + (panel.right - panel.left - 28) * (key[3] == 'b' ? 0.6f : 0.4f), y + 8), 4, th::Accent);
        y += 18;
    }
}

std::wstring Widen(const std::string& ascii) { return std::wstring(ascii.begin(), ascii.end()); }

// The changelog, as tall as its text wraps in the card (up to kNotesMax).
float SettingsWindow::Impl::NotesHeight() const {
    const std::wstring text = NotesText();
    if (text.empty() || !dwrite || !notesText) return 40.0f;
    ComPtr<IDWriteTextLayout> layout;
    constexpr float kTextWidth = kWidth - kSidebar - 2 * kPad - 2 * 12.0f - 2 * 10.0f;
    if (FAILED(dwrite->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), notesText.Get(), kTextWidth, 4000.0f, layout.GetAddressOf())))
        return 40.0f;
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);
    return std::min(kNotesMax, metrics.height + 20.0f);
}

// The Updates page's card: what the last check found, the buttons, and the changelog when there is something new.
void SettingsWindow::Impl::PaintUpdates(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& r, int rowIndex) {
    const auto mix = [](const D2D1_COLOR_F& color, float alpha) { return D2D1::ColorF(color.r, color.g, color.b, alpha); };
    const auto fill = [&](const D2D1_RECT_F& rect, float radius, const D2D1_COLOR_F& color) {
        b->SetColor(color);
        c->FillRoundedRectangle(ui::RoundedRect(rect, radius), b);
    };
    const std::wstring current = Widen(BRUMA_VERSION);
    std::wstring headline, detail;
    bool bad = false;
    if (status.checking) {
        headline = Tr(L"Checking for updates...");
    } else if (status.available) {
        headline = core::i18n::Format(Tr(L"Bruma {0} is available"), {Widen(status.release.tag.substr(status.release.tag.rfind('v') == 0 ? 1 : 0))});
        detail = core::i18n::Format(Tr(L"You have version {0}"), {current});
    } else if (status.failed) {
        headline = Tr(L"Could not check for updates");
        detail = Tr(L"Check your connection and try again");
    } else if (status.checked) {
        wchar_t when[16] = L"";
        const std::time_t at = static_cast<std::time_t>(status.checkedAt);
        std::tm local{};
        if (localtime_s(&local, &at) == 0) wcsftime(when, 16, L"%H:%M", &local);
        headline = Tr(L"Bruma is up to date");
        detail = core::i18n::Format(Tr(L"Version {0}, checked at {1}"), {current, when});
    } else {
        headline = core::i18n::Format(Tr(L"Bruma {0}"), {current});
        detail = Tr(L"Not checked yet");
    }
    if (!updateNote.empty()) {
        detail = updateNote;
        bad = true;
    }

    const float buttons = status.available ? 252.0f : 126.0f;
    b->SetColor(th::Text);
    Text(c, b, body.Get(), headline, D2D1::RectF(r.left + 16, r.top + 8, r.right - buttons - 8, r.top + 34));
    b->SetColor(bad ? th::Danger : th::TextDim);
    Text(c, b, fine.Get(), detail, D2D1::RectF(r.left + 16, r.top + 34, r.right - buttons - 8, r.top + 54));

    // "Check now" is quiet; "Update" is the one thing to do when there is something new.
    const D2D1_RECT_F check = D2D1::RectF(r.right - 16 - 110, r.top + 14, r.right - 16, r.top + 46);
    fill(check, 8, mix(th::Ink, status.checking ? 0.05f : 0.10f));
    b->SetColor(status.checking ? th::TextDim : th::Text);
    Text(c, b, body.Get(), Tr(L"Check now"), check, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (!status.checking) hits.push_back({check, rowIndex, 4});
    if (status.available) {
        const D2D1_RECT_F update = D2D1::RectF(check.left - 10 - 110, check.top, check.left - 10, check.bottom);
        fill(update, 8, th::Accent);
        b->SetColor(th::BarBg);
        Text(c, b, body.Get(), Tr(L"Update"), update, DWRITE_TEXT_ALIGNMENT_CENTER);
        hits.push_back({update, rowIndex, 5});

        b->SetColor(th::TextDim);
        Text(c, b, fine.Get(), Tr(L"What's new"), D2D1::RectF(r.left + 16, r.top + kUpdateTop + 2, r.right - 16, r.top + kUpdateTop + 24));
        const D2D1_RECT_F box = D2D1::RectF(r.left + 12, r.top + kUpdateTop + 28, r.right - 12, r.bottom - 14);
        fill(box, 8, mix(th::Ink, 0.06f));
        std::wstring text = NotesText();
        if (text.empty()) text = Tr(L"No release notes.");
        b->SetColor(th::Text);
        c->DrawText(text.c_str(), static_cast<UINT32>(text.size()), notesText.Get(),
                    D2D1::RectF(box.left + 10, box.top + 10, box.right - 10, box.bottom - 10), b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void SettingsWindow::Impl::Paint() {
    if (!device || !hwnd) return;
    RECT client{};
    GetClientRect(hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    const float dpi = static_cast<float>(GetDpiForWindow(hwnd));
    if (!surface.Valid()) {
        if (!surface.Attach(*device, hwnd, client.right, client.bottom, dpi)) return;
    } else if (!surface.Resize(*device, client.right, client.bottom)) {
        return;
    }
    hits.clear();
    items.clear();
    if (updates) status = updates->Status();
    seenRevision = status.revision;
    surface.Draw(*device, [&](ID2D1DeviceContext* c, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> brush;
        c->CreateSolidColorBrush(th::BarBg, brush.GetAddressOf());
        if (!brush) return;
        ID2D1SolidColorBrush* b = brush.Get();
        const auto fill = [&](const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color) {
            b->SetColor(color);
            c->FillRoundedRectangle(ui::RoundedRect(r, radius), b);
        };
        const auto mix = [](const D2D1_COLOR_F& color, float alpha) { return D2D1::ColorF(color.r, color.g, color.b, alpha); };
        const auto glyph = [&](const wchar_t* g, const D2D1_RECT_F& r, const D2D1_COLOR_F& color) {
            b->SetColor(color);
            c->DrawText(g, static_cast<UINT32>(wcslen(g)), icon.Get(), r, b);
        };

        c->Clear(th::BarBg);
        fill(D2D1::RectF(0, 0, kSidebar, height), 0, th::GroupBg);

        // Sidebar: the window's name where a title bar would be, then the pages.
        b->SetColor(th::Text);
        Text(c, b, body.Get(), Tr(L"Bruma settings"), D2D1::RectF(18, 0, kSidebar - 8, kCaption));
        for (size_t i = 0; i < pages.size(); ++i) {
            const float top = kCaption + 8 + i * (kItemHeight + 2);
            const D2D1_RECT_F r = D2D1::RectF(10, top, kSidebar - 10, top + kItemHeight);
            items.push_back(r);
            const bool current = static_cast<int>(i) == page;
            if (current) fill(r, 8, th::AccentSoft);
            else if (static_cast<int>(i) == hoverPage) fill(r, 8, th::HoverBg);
            b->SetColor(current ? th::Text : th::TextDim);
            c->DrawText(pages[i].glyph, static_cast<UINT32>(wcslen(pages[i].glyph)), icon.Get(), D2D1::RectF(r.left + 4, r.top, r.left + 36, r.bottom), b);
            Text(c, b, body.Get(), Tr(pages[i].title), D2D1::RectF(r.left + 40, r.top, r.right - 6, r.bottom));
        }

        // Content.
        const Page& current = pages[static_cast<size_t>(page)];
        b->SetColor(th::Text);
        Text(c, b, title.Get(), Tr(current.title), D2D1::RectF(kSidebar + kPad, kCaption - 2, width - kPad, kCaption + 46));
        constexpr float kTop = kCaption + 62.0f;
        float total = 0.0f;
        for (const Row& row : current.rows) total += RowHeight(row);
        maxScroll = std::max(0.0f, total - (height - kTop - 8.0f));
        scroll = std::min(scroll, maxScroll);
        c->PushAxisAlignedClip(D2D1::RectF(kSidebar, kTop - 6, width, height), D2D1_ANTIALIAS_MODE_ALIASED);
        float y = kTop - scroll;
        for (size_t i = 0; i < current.rows.size(); ++i) {
            const Row& row = current.rows[i];
            const float rowHeight = RowHeight(row);
            const D2D1_RECT_F r = D2D1::RectF(kSidebar + kPad, y, width - kPad, y + rowHeight - 4);
            y += rowHeight;
            if (r.bottom < kTop - 6 || r.top > height) continue; // not on screen: no work, no hit
            const bool plain = row.kind != Kind::Bar && row.kind != Kind::Updates && row.kind != Kind::Preview;
            fill(r, 10, plain && static_cast<int>(i) == hoverRow ? th::HoverBg : th::GroupBg);
            if (r.bottom > kTop && row.kind != Kind::Preview) hits.push_back({r, static_cast<int>(i)}); // a row scrolled out above is not clickable

            if (row.kind == Kind::Bar) {
                PaintBarEditor(c, b, r, static_cast<int>(i));
                continue;
            }
            if (row.kind == Kind::Updates) {
                PaintUpdates(c, b, r, static_cast<int>(i));
                continue;
            }
            if (row.kind == Kind::Preview) {
                PaintPagePreview(c, b, row.key, r);
                continue;
            }
            const bool enabled = Enabled(row);
            std::wstring hint = row.hint[0] ? Tr(row.hint) : L"";
            if (row.kind == Kind::Hotkey) {
                if (!captureNote.empty() && captureRow == static_cast<int>(i)) hint = captureNote;
                else if (settings->Bool("spotlight.enabled") && settings->Bool("spotlight.win_key")) hint = Tr(L"Turn off 'Open with the Windows key' to use a shortcut");
            }
            const bool hasHint = !hint.empty();
            // The text stops where the control starts: a toggle is narrow, a button wider, a choice widest.
            const bool resettable = row.kind == Kind::Button && row.resets[0] && !settings->Text(row.resets).empty();
            const float textRight = r.right - (row.kind == Kind::Toggle ? 80.0f : row.kind == Kind::Button ? (resettable ? 178.0f : 142.0f) : 230.0f);
            b->SetColor(enabled ? th::Text : th::TextDim);
            Text(c, b, body.Get(), Tr(row.label), D2D1::RectF(r.left + 16, r.top + (hasHint ? 2 : 0), textRight, r.bottom - (hasHint ? 14 : 0)));
            if (hasHint) {
                b->SetColor(th::TextDim);
                Text(c, b, fine.Get(), hint, D2D1::RectF(r.left + 16, r.bottom - 22, textRight, r.bottom - 4));
            }
            if (row.kind == Kind::Toggle) {
                const bool on = settings->Bool(row.key);
                const D2D1_RECT_F t = D2D1::RectF(r.right - 16 - 40, r.top + 11, r.right - 16, r.top + 31);
                // A rounded rectangle, not a pill, with fixed radii: ui::RoundedRect scales them with the corner
                // setting, and a radius over half the height bends the ends into ovals.
                b->SetColor(on ? th::Accent : mix(th::Ink, 0.18f));
                c->FillRoundedRectangle(D2D1::RoundedRect(t, 6, 6), b);
                const float knob = on ? t.right - 10 : t.left + 10;
                const float cy = (t.top + t.bottom) / 2;
                b->SetColor(on ? th::Text : th::TextDim);
                c->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(knob - 6, cy - 6, knob + 6, cy + 6), 4, 4), b);
            } else if (row.kind == Kind::Slider) {
                const int value = std::clamp(settings->Int(row.key), row.min, row.max);
                const float cy = (r.top + r.bottom) / 2;
                const D2D1_RECT_F track = D2D1::RectF(r.right - 16 - 190, cy - 2, r.right - 16 - 62, cy + 2);
                const float fraction = row.max > row.min ? static_cast<float>(value - row.min) / static_cast<float>(row.max - row.min) : 0.0f;
                const float knobX = track.left + (track.right - track.left) * fraction;
                fill(track, 2, mix(th::Ink, enabled ? 0.18f : 0.10f));
                if (enabled) fill(D2D1::RectF(track.left, track.top, knobX, track.bottom), 2, th::Accent);
                const bool grabbed = enabled && drag == Drag::Slider && dragRow == static_cast<int>(i);
                b->SetColor(mix(th::Accent, grabbed ? 0.28f : 0.0f));
                c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, cy), 14, 14), b);
                b->SetColor(enabled ? th::Text : mix(th::Ink, 0.30f));
                c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, cy), 8, 8), b);
                if (enabled) {
                    b->SetColor(th::Accent);
                    c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, cy), 4.5f, 4.5f), b);
                }
                b->SetColor(th::TextDim);
                Text(c, b, body.Get(), std::to_wstring(value) + L" " + row.unit, D2D1::RectF(track.right + 10, r.top, r.right - 12, r.bottom), DWRITE_TEXT_ALIGNMENT_TRAILING);
                if (enabled) hits.push_back({D2D1::RectF(track.left, cy - 16, track.right, cy + 16), static_cast<int>(i), 3});
            } else if (row.kind == Kind::Choice) {
                std::wstring shown;
                const std::string value = settings->Text(row.key);
                for (const Choice& choice : row.choices()) {
                    if (choice.value == value) shown = choice.label;
                }
                const D2D1_RECT_F t = D2D1::RectF(r.right - 16 - 200, r.top + 7, r.right - 16, r.bottom - 11);
                fill(t, 8, mix(th::Ink, 0.10f));
                b->SetColor(th::Text);
                Text(c, b, body.Get(), shown, D2D1::RectF(t.left + 12, t.top, t.right - 28, t.bottom));
                b->SetColor(th::TextDim);
                c->DrawText(L"", 1, icon.Get(), D2D1::RectF(t.right - 28, t.top, t.right - 6, t.bottom), b);
            } else if (row.kind == Kind::Hotkey) {
                const bool capturing = captureRow == static_cast<int>(i);
                const D2D1_RECT_F t = D2D1::RectF(r.right - 16 - 200, r.top + 7, r.right - 16, r.bottom - 11);
                fill(t, 8, capturing ? th::AccentSoft : mix(th::Ink, 0.10f));
                std::wstring shown = Tr(L"Press the new shortcut...");
                if (!capturing) {
                    shown.clear();
                    for (const char ch : settings->Text(row.key)) shown += static_cast<wchar_t>(ch);
                }
                b->SetColor(enabled ? th::Text : th::TextDim);
                Text(c, b, body.Get(), shown, t, DWRITE_TEXT_ALIGNMENT_CENTER);
            } else if (row.kind == Kind::Button) {
                const D2D1_RECT_F t = D2D1::RectF(r.right - 16 - 110, r.top + 7, r.right - 16, r.bottom - 11);
                fill(t, 8, th::AccentSoft);
                b->SetColor(th::Text);
                Text(c, b, body.Get(), Tr(row.button[0] ? row.button : L"Restore"), t, DWRITE_TEXT_ALIGNMENT_CENTER);
                if (resettable) {
                    const D2D1_RECT_F again = D2D1::RectF(t.left - 8 - 30, t.top, t.left - 8, t.bottom);
                    fill(again, 8, th::AccentSoft);
                    glyph(L"", again, th::Text);
                    if (enabled) hits.push_back({again, static_cast<int>(i), 6});
                }
            }
        }
        c->PopAxisAlignedClip();

        // The window's own buttons, over everything.
        const float margin = (kCaption - kCloseSize) / 2;
        closeRect = D2D1::RectF(width - margin - kCloseSize, margin, width - margin, margin + kCloseSize);
        if (closeHover) fill(closeRect, 8, th::Danger);
        glyph(L"", closeRect, closeHover ? D2D1::ColorF(1, 1, 1, 1) : th::TextDim);

        b->SetColor(mix(th::Ink, 0.10f)); // a hairline so the window reads against any wallpaper
        c->DrawRoundedRectangle(ui::RoundedRect(D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f), 8), b, 1.0f);
    });
}

// The preview at the top of the Control Center, Island and Dock pages: the piece drawn over a patch of desktop.
void SettingsWindow::Impl::PaintPagePreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const std::string& which, const D2D1_RECT_F& r) {
    const D2D1_RECT_F area = D2D1::RectF(r.left + 14, r.top + 14, r.right - 14, r.bottom - 14);
    if (which == "island") { // the bar with the collapsed island, and the expanded one under it
        PaintBarPreview(c, b, icon.Get(), fine.Get(), *settings, D2D1::RectF(area.left, area.top, area.right, area.top + 56), ShownIcons());
        PaintIslandPreview(c, b, body.Get(), *settings, D2D1::RectF(area.left, area.top + 66, area.right, area.bottom));
        return;
    }
    Fill(c, b, area, 10, Mix(th::Accent, 0.18f)); // the desktop behind it
    const D2D1_RECT_F inset = D2D1::RectF(area.left, area.top + 8, area.right, area.bottom - 8);
    if (which == "dock") PaintDockPreview(c, b, body.Get(), *settings, inset, 0.7f, true);
    else PaintControlCenterPreview(c, b, icon.Get(), *settings, inset);
}

// The bar's row: a preview on top, and under it the icons of the right pill in one list. Each line is an icon
// with a grip to drag it and an eye to show or hide it, so one control does what two used to.
void SettingsWindow::Impl::PaintBarEditor(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& r, int rowIndex) {
    const auto mix = [](const D2D1_COLOR_F& color, float alpha) { return D2D1::ColorF(color.r, color.g, color.b, alpha); };
    const auto fill = [&](const D2D1_RECT_F& rect, float radius, const D2D1_COLOR_F& color) {
        b->SetColor(color);
        c->FillRoundedRectangle(ui::RoundedRect(rect, radius), b);
    };
    const auto glyph = [&](const wchar_t* g, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color) {
        b->SetColor(color);
        c->DrawText(g, static_cast<UINT32>(wcslen(g)), icon.Get(), rect, b);
    };

    const std::vector<int> shown = ShownIcons();
    const float listTop = r.top + kBarListTop;
    // While an icon is dragged the others make room for it, and the preview follows.
    std::vector<int> order = shown;
    const bool dragging = drag == Drag::Icon && dragMoved && dragSlot >= 0 && dragSlot < static_cast<int>(shown.size());
    float grabbedTop = 0.0f;
    if (dragging) {
        const float last = listTop + (static_cast<float>(shown.size()) - 1.0f) * kBarLine;
        grabbedTop = std::clamp(dragY - dragGrab, listTop, last);
        core::MoveSystemIconTo(order, dragSlot, DragTarget(listTop, shown.size()));
    }
    PaintBarPreview(c, b, icon.Get(), fine.Get(), *settings, D2D1::RectF(r.left + 14, r.top + 14, r.right - 14, r.top + 14 + 56), order);

    b->SetColor(th::Text);
    Text(c, b, body.Get(), Tr(L"Icons on the right"), D2D1::RectF(r.left + 16, r.top + 82, r.right - 16, r.top + 102));
    b->SetColor(th::TextDim);
    Text(c, b, fine.Get(), Tr(L"Drag to change the order; the eye shows or hides an icon"), D2D1::RectF(r.left + 16, r.top + 102, r.right - 16, r.top + 120));

    const std::vector<int> listed = core::AllSystemItems(order);
    const auto lineRect = [&](float top) { return D2D1::RectF(r.left + 14, top, r.right - 14, top + kBarLine - 4); };
    const auto drawLine = [&](int item, const D2D1_RECT_F& line, bool on, bool lifted) {
        fill(line, 8, lifted ? mix(th::Accent, 0.28f) : mix(th::Ink, on ? 0.07f : 0.03f));
        const D2D1_COLOR_F ink = on ? D2D1::ColorF(th::Text.r, th::Text.g, th::Text.b, 1.0f) : th::TextDim;
        if (on) { // the grip: six dots
            b->SetColor(th::TextDim);
            for (int col = 0; col < 2; ++col) {
                for (int dot = 0; dot < 3; ++dot) {
                    c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(line.left + 14 + col * 6, (line.top + line.bottom) / 2 - 6 + dot * 6), 1.4f, 1.4f), b);
                }
            }
        }
        glyph(kIconGlyphs[item], D2D1::RectF(line.left + 30, line.top, line.left + 58, line.bottom), ink);
        b->SetColor(ink);
        Text(c, b, body.Get(), Tr(kIconLabels[item]), D2D1::RectF(line.left + 66, line.top, line.right - 50, line.bottom));
        glyph(on ? th::glyph::View : th::glyph::Hide, D2D1::RectF(line.right - 44, line.top, line.right - 8, line.bottom), ink);
    };
    for (size_t i = 0; i < listed.size(); ++i) {
        const bool on = i < order.size();
        const bool isGrabbed = dragging && on && listed[i] == shown[static_cast<size_t>(dragSlot)];
        const D2D1_RECT_F line = lineRect(listTop + static_cast<float>(i) * kBarLine);
        if (!isGrabbed) drawLine(listed[i], line, on, false);
        if (drag != Drag::None) continue; // no clicks while one is held
        if (on) {
            hits.push_back({D2D1::RectF(line.left, line.top, line.right - 48, line.bottom), rowIndex, 2, static_cast<int>(i)});
            hits.push_back({D2D1::RectF(line.right - 48, line.top, line.right, line.bottom), rowIndex, 1, static_cast<int>(i)});
        } else {
            hits.push_back({line, rowIndex, 1, static_cast<int>(i)});
        }
    }
    if (dragging) drawLine(shown[static_cast<size_t>(dragSlot)], lineRect(grabbedTop), true, true);
}

// The place in the shown list the dragged icon would take if it were dropped now.
int SettingsWindow::Impl::DragTarget(float listTop, size_t shownCount) const {
    const float top = dragY - dragGrab;
    const int place = static_cast<int>(std::lround((top - listTop) / kBarLine));
    return std::clamp(place, 0, static_cast<int>(shownCount) - 1);
}

void SettingsWindow::Impl::Activate(int rowIndex, const D2D1_RECT_F& rect, int part, int slot) {
    const Row& row = pages[static_cast<size_t>(page)].rows[static_cast<size_t>(rowIndex)];
    if (!Enabled(row)) return;
    if (part == 6) { // the button beside a Button row that clears a setting
        settings->Set(row.resets, "");
        BuildPages();
        Paint();
        return;
    }
    if (row.kind == Kind::Hotkey) {
        captureRow = rowIndex;
        captureNote.clear();
        Paint();
        return;
    }
    if (row.kind == Kind::Updates) {
        updateNote.clear();
        if (part == 4 && updates) updates->CheckNow();
        if (part == 5 && !platform::LaunchUpdater()) updateNote = Tr(L"The installer was not found next to Bruma");
        Paint();
        return;
    }
    if (row.kind == Kind::Bar) {
        if (part != 1) return;
        std::vector<int> shown = ShownIcons();
        const std::vector<int> listed = core::AllSystemItems(shown);
        if (slot < 0 || slot >= static_cast<int>(listed.size())) return;
        if (core::SetSystemIconShown(shown, listed[static_cast<size_t>(slot)], slot >= static_cast<int>(shown.size()))) {
            settings->Change("bar.icons", core::SerializeSystemIcons(shown));
        }
    } else if (row.kind == Kind::Toggle) {
        settings->ChangeBool(row.key, !settings->Bool(row.key));
    } else if (row.kind == Kind::Button) {
        if (row.action) row.action();
    } else if (row.kind == Kind::Choice) {
        const float k = GetDpiForWindow(hwnd) / 96.0f;
        POINT corner{static_cast<LONG>(rect.right * k), static_cast<LONG>(rect.top * k)};
        POINT bottom{static_cast<LONG>(rect.right * k), static_cast<LONG>(rect.bottom * k)};
        ClientToScreen(hwnd, &corner);
        ClientToScreen(hwnd, &bottom);
        const RECT anchor{corner.x - static_cast<LONG>(200 * k), corner.y + static_cast<LONG>(7 * k), corner.x - static_cast<LONG>(16 * k),
                          bottom.y - static_cast<LONG>(11 * k)};
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info);
        std::vector<MenuItem> menuItems;
        const std::vector<Choice> list = row.choices();
        const std::string current = settings->Text(row.key);
        for (size_t i = 0; i < list.size(); ++i) {
            MenuItem item;
            item.id = static_cast<int>(i);
            item.label = list[i].label;
            item.checked = list[i].value == current;
            menuItems.push_back(item);
        }
        const std::string key = row.key;
        menu.ShowAt(menuItems, anchor, info.rcMonitor, [this, list, key](int id) {
            if (id >= 0 && id < static_cast<int>(list.size())) settings->Change(key, list[static_cast<size_t>(id)].value);
            platform::BringToFront(hwnd); // the menu had the focus; give it back so the window stays open
        });
        return;
    }
    Paint();
}

// The key that ends a capture: Esc cancels, a modifier alone waits for the key, a refused combination says why.
void SettingsWindow::Impl::CaptureKey(WPARAM vk) {
    if (vk == VK_ESCAPE) {
        captureRow = -1;
    } else if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU && vk != VK_LWIN && vk != VK_RWIN) {
        const auto held = [](int key) { return (GetKeyState(key) & 0x8000) != 0; };
        core::Chord chord;
        chord.vk = static_cast<unsigned>(vk);
        chord.mods.ctrl = held(VK_CONTROL);
        chord.mods.alt = held(VK_MENU);
        chord.mods.shift = held(VK_SHIFT);
        chord.mods.win = held(VK_LWIN) || held(VK_RWIN);
        if (core::IsValidSpotlightChord(chord)) {
            settings->Change(pages[static_cast<size_t>(page)].rows[static_cast<size_t>(captureRow)].key, core::FormatChordText(chord));
            captureRow = -1;
            captureNote.clear();
        } else {
            captureNote = Tr(L"Use Ctrl, Alt or Win plus a key");
        }
    }
    Paint();
}

void SettingsWindow::Impl::Click(float x, float y) {
    captureRow = -1; // a click anywhere ends a capture; the Hotkey row starts it again
    const auto inside = [&](const D2D1_RECT_F& r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; };
    if (inside(closeRect)) {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    for (size_t i = 0; i < items.size(); ++i) {
        const D2D1_RECT_F& r = items[i];
        if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
            page = static_cast<int>(i);
            hoverRow = -1;
            scroll = 0.0f;
            Paint();
            return;
        }
    }
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) { // the last one is the innermost: a button over its row
        const Hit& hit = *it;
        if (x >= hit.rect.left && x < hit.rect.right && y >= hit.rect.top && y < hit.rect.bottom) {
            Activate(hit.row, hit.rect, hit.part, hit.slot);
            return;
        }
    }
}

// A press on something that is dragged: the slider's track sets its value at once, an icon's grip picks it up.
void SettingsWindow::Impl::BeginPress(float x, float y) {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        const Hit& hit = *it;
        if (!(x >= hit.rect.left && x < hit.rect.right && y >= hit.rect.top && y < hit.rect.bottom)) continue;
        if (hit.part == 3) {
            drag = Drag::Slider;
            dragRow = hit.row;
            dragTrack = hit.rect;
            SetCapture(hwnd);
            MovePress(x, y);
        } else if (hit.part == 2) {
            drag = Drag::Icon;
            dragRow = hit.row;
            dragSlot = hit.slot;
            dragStartY = dragY = y;
            dragGrab = y - hit.rect.top;
            dragMoved = false;
            SetCapture(hwnd);
        }
        return;
    }
}

void SettingsWindow::Impl::MovePress(float x, float y) {
    if (drag == Drag::Slider) {
        const Row& row = pages[static_cast<size_t>(page)].rows[static_cast<size_t>(dragRow)];
        const float fraction = std::clamp((x - dragTrack.left) / (dragTrack.right - dragTrack.left), 0.0f, 1.0f);
        const int value = row.min + static_cast<int>(std::lround(fraction * static_cast<float>(row.max - row.min)));
        if (value != settings->Int(row.key)) settings->Change(row.key, std::to_string(value));
    } else if (drag == Drag::Icon) {
        dragY = y;
        if (std::fabs(y - dragStartY) > 4.0f) dragMoved = true;
    }
    Paint();
}

void SettingsWindow::Impl::EndPress() {
    const Drag was = drag;
    drag = Drag::None; // first, so releasing the capture does not look like a cancelled drag
    if (GetCapture() == hwnd) ReleaseCapture();
    if (was == Drag::Icon && dragMoved) {
        std::vector<int> shown = ShownIcons();
        // The row that holds the editor tells where its list starts: it is the one the press began on.
        float listTop = 0.0f;
        for (const Hit& hit : hits) {
            if (hit.row == dragRow && hit.part == 0) listTop = hit.rect.top + kBarListTop;
        }
        if (core::MoveSystemIconTo(shown, dragSlot, DragTarget(listTop, shown.size()))) {
            settings->Change("bar.icons", core::SerializeSystemIcons(shown));
        }
    }
    dragMoved = false;
    dragSlot = -1;
    Paint();
}

LRESULT CALLBACK SettingsWindow::Impl::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    Impl* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return DefWindowProcW(window, message, wParam, lParam);
    }
    if (!self) return DefWindowProcW(window, message, wParam, lParam);
    const auto dip = [&](LPARAM l, float& x, float& y) {
        const float k = GetDpiForWindow(window) / 96.0f;
        x = GET_X_LPARAM(l) / k;
        y = GET_Y_LPARAM(l) / k;
    };
    switch (message) {
    case WM_PAINT:
        ValidateRect(window, nullptr);
        self->Paint();
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_NCCALCSIZE:
        if (wParam) return 0; // the client is the whole window: there is no system title bar
        break;
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(window, &p);
        const float k = GetDpiForWindow(window) / 96.0f;
        const float x = p.x / k, y = p.y / k;
        const auto inside = [&](const D2D1_RECT_F& r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; };
        // The top strip drags the window, except on its close button. The window has a fixed size: no edges.
        if (y >= 0 && y < kCaption && !inside(self->closeRect)) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_ACTIVATE:
        // Settings is a quick panel: clicking anywhere else puts it away.
        // Raising the window from the hotkey bounces the focus for an instant, so look again once it settles.
        if (LOWORD(wParam) == WA_INACTIVE && IsWindowVisible(window)) PostMessageW(window, kWmCheckFocus, 0, 0);
        return 0;
    case WM_TIMER:
        if (wParam == kUpdateTimer) {
            // The check runs on another thread: redraw when it has something new to show.
            if (self->updates && IsWindowVisible(window) && self->updates->Status().revision != self->seenRevision) self->Paint();
            return 0;
        }
        [[fallthrough]];
    case kWmCheckFocus:
        // Its own dropdown takes the focus while it is open: that is not leaving. Look again when it closes.
        if (self->menu.Visible()) {
            SetTimer(window, kFocusTimer, 150, nullptr);
            return 0;
        }
        KillTimer(window, kFocusTimer);
        if (!self->choosing && GetForegroundWindow() != window && IsWindowVisible(window)) ShowWindow(window, SW_HIDE);
        return 0;
    case kWmFolderChosen: // the chooser closed: Settings is itself again, with the new folder
        EnableWindow(window, TRUE);
        self->BuildPages();
        if (IsWindowVisible(window)) {
            SetForegroundWindow(window);
            self->Paint();
        }
        return 0;
    case WM_MOUSEMOVE: {
        float x, y;
        dip(lParam, x, y);
        if (!self->tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            self->tracking = TrackMouseEvent(&track) != FALSE;
        }
        if (self->drag != Drag::None) {
            self->MovePress(x, y);
            return 0;
        }
        const auto inside = [&](const D2D1_RECT_F& r) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; };
        const bool captionHover = inside(self->closeRect);
        int pageHover = -1, rowHover = -1;
        for (size_t i = 0; i < self->items.size(); ++i) {
            if (inside(self->items[i])) pageHover = static_cast<int>(i);
        }
        for (const Hit& hit : self->hits) {
            if (inside(hit.rect)) rowHover = hit.row;
        }
        if (pageHover != self->hoverPage || rowHover != self->hoverRow || captionHover != self->closeHover) {
            self->hoverPage = pageHover;
            self->hoverRow = rowHover;
            self->closeHover = captionHover;
            self->Paint();
        }
        return 0;
    }
    case WM_NCMOUSEMOVE:
    case WM_MOUSELEAVE:
        if (message == WM_MOUSELEAVE) self->tracking = false;
        if (self->closeHover || self->hoverRow != -1 || self->hoverPage != -1) {
            self->closeHover = false;
            self->hoverRow = -1;
            self->hoverPage = -1;
            self->Paint();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        float x, y;
        dip(lParam, x, y);
        self->BeginPress(x, y);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (self->drag != Drag::None) {
            self->EndPress();
            return 0;
        }
        float x, y;
        dip(lParam, x, y);
        self->Click(x, y);
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (self->drag != Drag::None) self->EndPress(); // the press was taken away (another window, Alt+Tab)
        return 0;
    case WM_MOUSEWHEEL: {
        const float k = GetDpiForWindow(window) / 96.0f;
        const float step = GET_WHEEL_DELTA_WPARAM(wParam) / static_cast<float>(WHEEL_DELTA) * 60.0f / k * k;
        self->scroll = std::clamp(self->scroll - step, 0.0f, self->maxScroll);
        self->Paint();
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: // Alt+Space arrives here: swallowed while capturing, so the window menu does not open
        if (self->captureRow >= 0) self->CaptureKey(wParam);
        else if (message == WM_KEYDOWN && wParam == VK_ESCAPE) ShowWindow(window, SW_HIDE);
        else if (message == WM_SYSKEYDOWN) break;
        return 0;
    case WM_SYSKEYUP:
    case WM_SYSCHAR:
        if (self->captureRow >= 0) return 0;
        break;
    case WM_CLOSE:
        ShowWindow(window, SW_HIDE);
        return 0;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(window, nullptr, target->left, target->top, target->right - target->left, target->bottom - target->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

SettingsWindow::SettingsWindow() : impl_(std::make_unique<Impl>()) {}
SettingsWindow::~SettingsWindow() = default;

// Bruma's explorer in the Open and Save dialogs lives in the registry and in a list file, not in settings.ini:
// the file's own state is the truth, so the two settings are brought in line with it at start, and from then on
// a change in the window is written through to them.
namespace {
std::wstring DialogDll() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir = exe;
    dir.erase(dir.find_last_of(L'\\') + 1);
    return dir + L"BrumaDialog.dll";
}

void SyncDialogs(platform::SettingsStore& settings) {
    const std::wstring dll = DialogDll();
    const bool on = platform::DialogHookEnabled(dll);
    if (settings.Bool("explorer.dialogs") != on) settings.SetBool("explorer.dialogs", on);
    const char* scope = platform::DialogProgramsAll() ? "all" : "listed";
    if (settings.Text("explorer.dialog_scope") != scope) settings.Set("explorer.dialog_scope", scope);
    settings.Subscribe([&settings, dll](const std::string& key) {
        if (key == "explorer.dialogs") {
            const bool want = settings.Bool("explorer.dialogs");
            if (want == platform::DialogHookEnabled(dll)) return;
            if (!want) {
                platform::DisableDialogHook(dll);
            } else if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES || !platform::EnableDialogHook(dll)) {
                settings.SetBool("explorer.dialogs", false); // no dll beside Bruma.exe: nothing was changed
            } else {
                platform::EnsureDialogProgramList();
            }
        } else if (key == "explorer.dialog_scope") {
            platform::SetDialogProgramsAll(settings.Text("explorer.dialog_scope") == "all");
        }
    });
}
} // namespace

bool SettingsWindow::Start(HINSTANCE instance, gfx::Device& device, platform::SettingsStore& settings) {
    if (impl_->hwnd) return true;
    impl_->device = &device;
    impl_->settings = &settings;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(impl_->dwrite.GetAddressOf()))) ||
        !impl_->Format(impl_->body, th::UiFont, 13.5f, DWRITE_FONT_WEIGHT_NORMAL) ||
        !impl_->Format(impl_->fine, th::UiFont, 11.5f, DWRITE_FONT_WEIGHT_NORMAL) ||
        !impl_->Format(impl_->title, th::UiFont, 24.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD) ||
        !impl_->Format(impl_->icon, th::IconFont, 15.0f, DWRITE_FONT_WEIGHT_NORMAL) ||
        !impl_->Format(impl_->notesText, th::UiFont, 12.5f, DWRITE_FONT_WEIGHT_NORMAL)) {
        return false;
    }
    impl_->notesText->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    impl_->notesText->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    impl_->icon->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    SyncDialogs(settings);
    impl_->BuildPages();
    impl_->menu.Create(instance, device, true);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = Impl::WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    const UINT dpi = GetDpiForSystem();
    const float k = dpi / 96.0f;
    // No system title bar: the client is the whole window and the top strip is drawn here (see WM_NCHITTEST).
    // WS_THICKFRAME is only there for the shadow and the rounded corners; the window cannot be resized.
    const DWORD style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_SYSMENU;
    const int w = static_cast<int>(kWidth * k), h = static_cast<int>(kHeight * k);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    impl_->hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, kClassName, Tr(L"Bruma settings"), style,
                                  work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h,
                                  nullptr, nullptr, instance, impl_.get());
    if (!impl_->hwnd) return false;
    SetTimer(impl_->hwnd, kUpdateTimer, 400, nullptr);
    const int round = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(impl_->hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
    Repaint();
    return true;
}

void SettingsWindow::SetReportHandler(std::function<void()> handler) { impl_->onReport = std::move(handler); }

void SettingsWindow::SetFolderChooser(std::function<std::wstring(const std::wstring&, HWND)> chooser) {
    impl_->chooseFolder = std::move(chooser);
}

void SettingsWindow::SetCloseHandler(std::function<void(bool)> handler) { impl_->onClose = std::move(handler); }

void SettingsWindow::SetTourHandler(std::function<void()> handler) { impl_->onTour = std::move(handler); }

void SettingsWindow::SetUpdates(platform::UpdateChecker* updates) { impl_->updates = updates; }

void SettingsWindow::Repaint() {
    if (!impl_->hwnd) return;
    const BOOL dark = th::IsLight() ? FALSE : TRUE;
    DwmSetWindowAttribute(impl_->hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    SetWindowTextW(impl_->hwnd, Tr(L"Bruma settings"));
    if (IsWindowVisible(impl_->hwnd)) impl_->Paint();
}

void SettingsWindow::Toggle() {
    if (!impl_->hwnd) return;
    if (IsWindowVisible(impl_->hwnd) && GetForegroundWindow() == impl_->hwnd) {
        ShowWindow(impl_->hwnd, SW_HIDE);
        return;
    }
    Repaint();
    ShowWindow(impl_->hwnd, SW_SHOW);
    if (IsIconic(impl_->hwnd)) ShowWindow(impl_->hwnd, SW_RESTORE);
    // Above everything, whatever had the focus (a plain HWND_TOP stays behind some windows).
    SetWindowPos(impl_->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    platform::BringToFront(impl_->hwnd); // from the hotkey Bruma is not the foreground process: a plain call is refused
    impl_->Paint();
}

void SettingsWindow::OpenUpdates() {
    if (!impl_->hwnd) return;
    impl_->page = static_cast<int>(impl_->pages.size()) - 1; // Updates is the last page
    impl_->hoverRow = -1;
    impl_->scroll = 0.0f;
    if (IsWindowVisible(impl_->hwnd) && GetForegroundWindow() == impl_->hwnd) impl_->Paint();
    else Toggle();
}

void SettingsWindow::Stop() {
    if (!impl_->hwnd) return;
    impl_->menu.Destroy();
    impl_->surface.Detach(*impl_->device);
    DestroyWindow(impl_->hwnd);
    impl_->hwnd = nullptr;
}

} // namespace bruma::shell

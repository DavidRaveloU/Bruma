#include "shell/settings_window.h"

#include <d2d1_3.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

#include "core/i18n.h"
#include "core/log.h"
#include "core/system_icons.h"
#include "platform/dialog_hook.h"
#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/settings_store.h"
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
constexpr float kHeight = 660.0f; // fits the longest page (Island) without scrolling
constexpr float kSidebar = 200.0f;
constexpr float kPad = 28.0f;
constexpr float kRowHeight = 50.0f;
constexpr float kItemHeight = 36.0f;

enum class Kind { Toggle, Choice, Button, Note, Order };

// The bar's right-pill icons, by the item index of core/system_icons.h.
const wchar_t* const kIconLabels[core::kSystemItemCount] = {
    TrMark(L"Volume"),         TrMark(L"Network"), TrMark(L"Microphone"),   TrMark(L"Bluetooth"),
    TrMark(L"Control Center"), TrMark(L"Battery"), TrMark(L"Keyboard layout"), TrMark(L"Color picker")};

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
    int slot = 0;                          // Order only: the Nth line of the icon list
    const wchar_t* button = L"";           // Button only: its caption, "Restore" when empty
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
    ComPtr<IDWriteTextFormat> body, fine, title, icon;
    std::vector<Page> pages;
    int page = 0;
    int hoverPage = -1;
    int hoverRow = -1;
    float scroll = 0.0f; // DIPs the rows are moved up; the wheel changes it, a page change resets it
    float maxScroll = 0.0f;

    struct Hit {
        D2D1_RECT_F rect;
        int row;
        int part = 0; // Order rows: 1 show/hide, 2 move up, 3 move down
    };
    std::vector<Hit> hits;
    std::vector<D2D1_RECT_F> items;

    void BuildPages();
    float Dpi() const { return GetDpiForWindow(hwnd) / 96.0f * 96.0f; }
    void Paint();
    void Click(float x, float y);
    void Activate(int row, const D2D1_RECT_F& rect, int part = 0);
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

void SettingsWindow::Impl::BuildPages() {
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
    const auto dockSizes = [] {
        return std::vector<Choice>{{"small", Tr(L"Small")}, {"medium", Tr(L"Medium")}, {"large", Tr(L"Large")}};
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
    const auto dialogScopes = [] {
        return std::vector<Choice>{{"listed", Tr(L"Only the listed ones")}, {"all", Tr(L"Every program")}};
    };
    const auto themes = [] {
        return std::vector<Choice>{{"system", Tr(L"Use the system setting")}, {"light", Tr(L"Light")}, {"dark", Tr(L"Dark")}};
    };
    platform::SettingsStore* store = settings;
    pages = {
        {TrMark(L"General"), L"",
         {{Kind::Choice, TrMark(L"Language"), "language", L"", languages},
          {Kind::Toggle, TrMark(L"Open these settings with Win+I"), "settings.win_i", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Check for updates"), "updates.check", TrMark(L"Applies after restarting Bruma")},
          {Kind::Button, TrMark(L"Restore default settings"), "", TrMark(L"Your pins and tray choices stay"), {},
           [store] { store->Reset(); }}}},
        {TrMark(L"Appearance"), L"", {{Kind::Choice, TrMark(L"Theme"), "appearance.theme", L"", themes}}},
        {TrMark(L"Bar"), L"",
         {{Kind::Toggle, TrMark(L"Show the name of the app in focus"), "bar.app_name"},
          {Kind::Toggle, TrMark(L"Show the virtual desktop dots"), "bar.desktop_dots"},
          {Kind::Choice, TrMark(L"Space between the icons on the right"), "bar.spacing", L"", spacings},
          {Kind::Toggle, TrMark(L"Control Center: Wi-Fi"), "cc.wifi"},
          {Kind::Toggle, TrMark(L"Control Center: Bluetooth"), "cc.bluetooth"},
          {Kind::Toggle, TrMark(L"Control Center: Dark mode"), "cc.dark_mode"},
          {Kind::Toggle, TrMark(L"Control Center: Microphone"), "cc.mic"},
          {Kind::Toggle, TrMark(L"Control Center: Do Not Disturb"), "cc.quiet"},
          {Kind::Toggle, TrMark(L"Control Center: Brightness"), "cc.brightness"},
          {Kind::Toggle, TrMark(L"Control Center: Volume"), "cc.volume"},
          {Kind::Order, L"", "", L"", {}, {}, 0}, {Kind::Order, L"", "", L"", {}, {}, 1},
          {Kind::Order, L"", "", L"", {}, {}, 2}, {Kind::Order, L"", "", L"", {}, {}, 3},
          {Kind::Order, L"", "", L"", {}, {}, 4}, {Kind::Order, L"", "", L"", {}, {}, 5},
          {Kind::Order, L"", "", L"", {}, {}, 6}, {Kind::Order, L"", "", L"", {}, {}, 7}}},
        {TrMark(L"Island"), L"",
         {{Kind::Toggle, TrMark(L"Show the island"), "island.enabled", TrMark(L"The centre of the bar stays empty when it is off")},
          {Kind::Choice, TrMark(L"How long a notice stays"), "notice.seconds", L"", noticeTimes},
          {Kind::Toggle, TrMark(L"Media tab"), "island.media", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Weather tab"), "island.weather", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Timers tab"), "island.timers", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Clipboard tab"), "island.clipboard", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Wallpaper tab"), "island.wallpaper", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Lyrics"), "lyrics", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Lyrics line in the bar"), "lyrics.bar"},
          {Kind::Toggle, TrMark(L"Lyrics button on the Media tab"), "lyrics.button"},
          {Kind::Toggle, TrMark(L"Microphone indicator"), "mic.dot", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Weather"), "weather", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Notice when something is copied"), "notice.clipboard"},
          {Kind::Toggle, TrMark(L"Notice when a drive is connected or removed"), "notice.drives"},
          {Kind::Toggle, TrMark(L"Notice when a Bluetooth device connects"), "notice.bluetooth"}}},
        {TrMark(L"Dock"), L"",
         {{Kind::Toggle, TrMark(L"Show the dock"), "dock.enabled", TrMark(L"Applies after restarting Bruma")},
          {Kind::Choice, TrMark(L"Icon size"), "dock.size", L"", dockSizes},
          {Kind::Toggle, TrMark(L"Magnify icons under the pointer"), "dock.magnify"},
          {Kind::Toggle, TrMark(L"Show apps that are open but not pinned"), "dock.running_apps"},
          {Kind::Toggle, TrMark(L"Show window previews"), "dock.previews"}}},
        {TrMark(L"Spotlight"), L"", {{Kind::Toggle, TrMark(L"Open with the Windows key"), "spotlight.win_key", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Answer calculations"), "spotlight.calculator"},
          {Kind::Toggle, TrMark(L"Offer to search the web"), "spotlight.web"}}},
        {TrMark(L"Files"), L"",
         {{Kind::Toggle, TrMark(L"Open the file explorer with Win+E"), "explorer.win_e", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Show in folder opens the file explorer"), "explorer.take_folders", TrMark(L"Applies after restarting Bruma")},
          {Kind::Choice, TrMark(L"New windows and tabs open as"), "explorer.view", L"", explorerViews},
          {Kind::Toggle, TrMark(L"Use Bruma's explorer in Open and Save dialogs"), "explorer.dialogs", TrMark(L"Hold Shift on a dialog for the system one")},
          {Kind::Choice, TrMark(L"Programs that use it"), "explorer.dialog_scope", L"", dialogScopes},
          {Kind::Button, TrMark(L"List of programs"), "", TrMark(L"One program per line; a leading minus leaves one out"), {},
           [] { ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + platform::EnsureDialogProgramList() + L"\"").c_str(), nullptr, SW_SHOWNORMAL); },
           0, TrMark(L"Edit")}}},
        {TrMark(L"Screenshots"), L"",
         {{Kind::Toggle, TrMark(L"Take Win+Shift+S"), "snip.intercept", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Save screenshots to a file"), "snip.save", TrMark(L"Applies after restarting Bruma")},
          {Kind::Toggle, TrMark(L"Show a thumbnail after a screenshot"), "snip.thumbnail", TrMark(L"Applies after restarting Bruma")}}},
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
    surface.Draw(*device, [&](ID2D1DeviceContext* c, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> brush;
        c->CreateSolidColorBrush(th::BarBg, brush.GetAddressOf());
        if (!brush) return;
        ID2D1SolidColorBrush* b = brush.Get();
        const auto fill = [&](const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color) {
            b->SetColor(color);
            c->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), b);
        };
        const auto mix = [](const D2D1_COLOR_F& color, float alpha) { return D2D1::ColorF(color.r, color.g, color.b, alpha); };

        c->Clear(th::BarBg);
        fill(D2D1::RectF(0, 0, kSidebar, height), 0, th::GroupBg);

        // Sidebar.
        for (size_t i = 0; i < pages.size(); ++i) {
            const D2D1_RECT_F r = D2D1::RectF(10, 16 + i * (kItemHeight + 2), kSidebar - 10, 16 + i * (kItemHeight + 2) + kItemHeight);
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
        Text(c, b, title.Get(), Tr(current.title), D2D1::RectF(kSidebar + kPad, 20, width - kPad, 64));
        constexpr float kTop = 76.0f;
        maxScroll = std::max(0.0f, current.rows.size() * kRowHeight - (height - kTop - 8.0f));
        scroll = std::min(scroll, maxScroll);
        c->PushAxisAlignedClip(D2D1::RectF(kSidebar, kTop - 6, width, height), D2D1_ANTIALIAS_MODE_ALIASED);
        float y = kTop - scroll;
        for (size_t i = 0; i < current.rows.size(); ++i) {
            const Row& row = current.rows[i];
            const D2D1_RECT_F r = D2D1::RectF(kSidebar + kPad, y, width - kPad, y + kRowHeight - 4);
            y += kRowHeight;
            fill(r, 10, static_cast<int>(i) == hoverRow ? th::HoverBg : th::GroupBg);
            if (r.bottom > kTop) hits.push_back({r, static_cast<int>(i)}); // a row scrolled out above is not clickable

            const bool hasHint = row.hint && row.hint[0];
            // The text stops where the control starts: a toggle is narrow, a button wider, a choice widest.
            const float textRight = r.right - (row.kind == Kind::Toggle ? 80.0f : row.kind == Kind::Button ? 142.0f : row.kind == Kind::Order ? 170.0f : 230.0f);
            b->SetColor(th::Text);
            std::wstring label = Tr(row.label);
            std::vector<int> shownIcons;
            if (row.kind == Kind::Order) {
                shownIcons = ShownIcons();
                const std::vector<int> listed = core::AllSystemItems(shownIcons);
                label = Tr(kIconLabels[listed[static_cast<size_t>(row.slot)]]);
            }
            Text(c, b, body.Get(), label, D2D1::RectF(r.left + 16, r.top + (hasHint ? 2 : 0), textRight, r.bottom - (hasHint ? 14 : 0)));
            if (hasHint) {
                b->SetColor(th::TextDim);
                Text(c, b, fine.Get(), Tr(row.hint), D2D1::RectF(r.left + 16, r.bottom - 22, textRight, r.bottom - 4));
            }
            if (row.kind == Kind::Order) {
                const bool on = row.slot < static_cast<int>(shownIcons.size());
                const D2D1_RECT_F t = D2D1::RectF(r.right - 16 - 40, r.top + 11, r.right - 16, r.top + 31);
                fill(t, 10, on ? th::Accent : mix(th::Ink, 0.18f));
                b->SetColor(on ? th::BarBg : th::Text);
                c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(on ? t.right - 10 : t.left + 10, (t.top + t.bottom) / 2), 7, 7), b);
                const D2D1_RECT_F down = D2D1::RectF(t.left - 12 - 30, r.top + 8, t.left - 12, r.top + 34);
                const D2D1_RECT_F up = D2D1::RectF(down.left - 6 - 30, r.top + 8, down.left - 6, r.top + 34);
                b->SetColor(on ? th::Text : th::TextDim);
                if (on) {
                    fill(up, 6, mix(th::Ink, 0.10f));
                    fill(down, 6, mix(th::Ink, 0.10f));
                    b->SetColor(th::Text);
                    c->DrawText(L"", 1, icon.Get(), up, b);
                    c->DrawText(L"", 1, icon.Get(), down, b);
                    hits.push_back({up, static_cast<int>(i), 2});
                    hits.push_back({down, static_cast<int>(i), 3});
                }
                hits.push_back({t, static_cast<int>(i), 1});
            }
            if (row.kind == Kind::Toggle) {
                const bool on = settings->Bool(row.key);
                const D2D1_RECT_F t = D2D1::RectF(r.right - 16 - 40, r.top + 11, r.right - 16, r.top + 31);
                fill(t, 10, on ? th::Accent : mix(th::Ink, 0.18f));
                const float knob = on ? t.right - 10 : t.left + 10;
                b->SetColor(on ? th::BarBg : th::Text);
                c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knob, (t.top + t.bottom) / 2), 7, 7), b);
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
            } else if (row.kind == Kind::Button) {
                const D2D1_RECT_F t = D2D1::RectF(r.right - 16 - 110, r.top + 7, r.right - 16, r.bottom - 11);
                fill(t, 8, th::AccentSoft);
                b->SetColor(th::Text);
                Text(c, b, body.Get(), Tr(row.button[0] ? row.button : L"Restore"), t, DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        }
        c->PopAxisAlignedClip();
    });
}

void SettingsWindow::Impl::Activate(int rowIndex, const D2D1_RECT_F& rect, int part) {
    const Row& row = pages[static_cast<size_t>(page)].rows[static_cast<size_t>(rowIndex)];
    if (row.kind == Kind::Order) {
        std::vector<int> shown = ShownIcons();
        const std::vector<int> listed = core::AllSystemItems(shown);
        const int item = listed[static_cast<size_t>(row.slot)];
        bool changed = false;
        if (part == 1) changed = core::SetSystemIconShown(shown, item, row.slot >= static_cast<int>(shown.size()));
        else if (part == 2) changed = core::MoveSystemIcon(shown, row.slot, -1);
        else if (part == 3) changed = core::MoveSystemIcon(shown, row.slot, +1);
        if (changed) settings->Change("bar.icons", core::SerializeSystemIcons(shown));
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
        });
        return;
    }
    Paint();
}

void SettingsWindow::Impl::Click(float x, float y) {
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
            Activate(hit.row, hit.rect, hit.part);
            return;
        }
    }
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
    case WM_MOUSEMOVE: {
        float x, y;
        dip(lParam, x, y);
        int pageHover = -1, rowHover = -1;
        for (size_t i = 0; i < self->items.size(); ++i) {
            const D2D1_RECT_F& r = self->items[i];
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) pageHover = static_cast<int>(i);
        }
        for (const Hit& hit : self->hits) {
            if (x >= hit.rect.left && x < hit.rect.right && y >= hit.rect.top && y < hit.rect.bottom) rowHover = hit.row;
        }
        if (pageHover != self->hoverPage || rowHover != self->hoverRow) {
            self->hoverPage = pageHover;
            self->hoverRow = rowHover;
            self->Paint();
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        float x, y;
        dip(lParam, x, y);
        self->Click(x, y);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        const float k = GetDpiForWindow(window) / 96.0f;
        const float step = GET_WHEEL_DELTA_WPARAM(wParam) / static_cast<float>(WHEEL_DELTA) * 60.0f / k * k;
        self->scroll = std::clamp(self->scroll - step, 0.0f, self->maxScroll);
        self->Paint();
        return 0;
    }
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) ShowWindow(window, SW_HIDE);
        return 0;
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
        !impl_->Format(impl_->icon, th::IconFont, 15.0f, DWRITE_FONT_WEIGHT_NORMAL)) {
        return false;
    }
    impl_->icon->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    SyncDialogs(settings);
    impl_->BuildPages();
    impl_->menu.Create(instance, device);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = Impl::WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    const UINT dpi = GetDpiForSystem();
    const float k = dpi / 96.0f;
    RECT frame{0, 0, static_cast<LONG>(kWidth * k), static_cast<LONG>(kHeight * k)};
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectExForDpi(&frame, style, FALSE, WS_EX_NOREDIRECTIONBITMAP, dpi);
    const int w = frame.right - frame.left, h = frame.bottom - frame.top;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    impl_->hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, kClassName, Tr(L"Bruma settings"), style,
                                  work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h,
                                  nullptr, nullptr, instance, impl_.get());
    if (!impl_->hwnd) return false;
    Repaint();
    return true;
}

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
    SetForegroundWindow(impl_->hwnd);
    impl_->Paint();
}

void SettingsWindow::Stop() {
    if (!impl_->hwnd) return;
    impl_->menu.Destroy();
    impl_->surface.Detach(*impl_->device);
    DestroyWindow(impl_->hwnd);
    impl_->hwnd = nullptr;
}

} // namespace bruma::shell

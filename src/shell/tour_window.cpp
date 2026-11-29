#include "shell/tour_window.h"

#include <d2d1_3.h>
#include <dwmapi.h>
#include <dwrite.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "core/i18n.h"
#include "core/system_icons.h"
#include "core/tour.h"
#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/focus.h"
#include "platform/settings_store.h"
#include "shell/settings_window.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

namespace th = ui::theme;
using core::TourStep;
using core::i18n::Tr;
using core::i18n::TrMark;
using Microsoft::WRL::ComPtr;

namespace {

constexpr wchar_t kClassName[] = L"BrumaTourWindow";
constexpr float kWidth = 720.0f;
constexpr float kHeight = 640.0f;
constexpr float kCaption = 44.0f; // the strip that drags the window; it holds the close button
constexpr float kCloseSize = 28.0f;
constexpr float kPad = 32.0f;
constexpr float kPreviewTop = 124.0f;
constexpr float kPreviewHeight = 130.0f;
constexpr float kRowsTop = 266.0f;
constexpr float kNavHeight = 36.0f;

// What a setting is called here. The words are the settings window's own, so they are translated already.
struct Label {
    const char* key;
    const wchar_t* text;
};
const Label kLabels[] = {
    {"bar.icons", TrMark(L"Icons on the right")},
    {"bar.spacing", TrMark(L"Space between the icons on the right")},
    {"bar.app_name", TrMark(L"Show the name of the app in focus")},
    {"bar.desktop_dots", TrMark(L"Show the virtual desktop dots")},
    {"dock.enabled", TrMark(L"Show the dock")},
    {"dock.size", TrMark(L"Icon size")},
    {"dock.magnify", TrMark(L"Magnify icons under the pointer")},
    {"island.enabled", TrMark(L"Show the island")},
    {"island.media", TrMark(L"Media tab")},
    {"island.weather", TrMark(L"Weather tab")},
    {"island.timers", TrMark(L"Timers tab")},
    {"island.clipboard", TrMark(L"Clipboard tab")},
    {"island.wallpaper", TrMark(L"Wallpaper tab")},
    {"spotlight.win_key", TrMark(L"Open Spotlight with the Windows key")},
    {"explorer.win_e", TrMark(L"Open the file explorer with Win+E")},
    {"appearance.theme", TrMark(L"Theme")},
    {"appearance.accent", TrMark(L"Accent colour")},
    {"appearance.corners", TrMark(L"Corners")},
    {"appearance.surfaces", TrMark(L"Bar and panels")},
    {"startup.run", TrMark(L"Start Bruma with the system")},
};

// The words of the choices the tour offers, by the value the file holds.
const Label kChoices[] = {
    {"system", TrMark(L"Use the system setting")}, {"light", TrMark(L"Light")},   {"dark", TrMark(L"Dark")},
    {"default", TrMark(L"Default")},               {"blue", TrMark(L"Blue")},     {"violet", TrMark(L"Violet")},
    {"green", TrMark(L"Green")},                   {"orange", TrMark(L"Orange")}, {"rose", TrMark(L"Rose")},
    {"windows", TrMark(L"Match Windows")},         {"sharp", TrMark(L"Sharper")}, {"normal", TrMark(L"Normal")},
    {"round", TrMark(L"Rounder")},                 {"solid", TrMark(L"Solid")},   {"soft", TrMark(L"Slightly see-through")},
    {"glass", TrMark(L"See-through")},             {"compact", TrMark(L"Compact")}, {"wide", TrMark(L"Wide")},
};

std::wstring Lookup(const Label* table, size_t count, const std::string& key) {
    for (size_t i = 0; i < count; ++i) {
        if (key == table[i].key) return Tr(table[i].text);
    }
    return {};
}

// A row's height with the gap under it: a switch or a slider is one line, a choice has its chips under the name,
// the bar's icons are two lines of chips.
float RowPitch(const core::SettingDef& def) {
    if (std::string_view(def.key) == "bar.icons") return 104.0f;
    return def.kind == core::SettingKind::Choice ? 74.0f : 44.0f;
}

} // namespace

struct TourWindow::Impl {
    gfx::Device* device = nullptr;
    platform::SettingsStore* settings = nullptr;
    HWND hwnd = nullptr;
    gfx::Surface surface;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> body, fine, title, icon, note;
    int step = 0;

    // Where a press lands and what it does; `act` gets the x of the press, so a slider can read its value there.
    struct Hit {
        D2D1_RECT_F rect;
        std::function<void(float)> act;
        bool drag = false;
    };
    std::vector<Hit> hits;
    std::function<void(float)> held; // the slider being dragged
    D2D1_RECT_F closeRect{};

    core::TourStep Current() const { return core::TourSteps()[static_cast<size_t>(step)]; }
    void Paint();
    void Done();
    bool Format(ComPtr<IDWriteTextFormat>& out, const wchar_t* font, float size, DWRITE_FONT_WEIGHT weight);
    void PaintPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& card);
    void PaintDock(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& area, float scale);
    void PaintIsland(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& area);
    void PaintSearch(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& area);
    void PaintRow(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const core::SettingDef& def, const D2D1_RECT_F& r);
    void Text(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* f, const std::wstring& s, const D2D1_RECT_F& r,
              const D2D1_COLOR_F& color, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
};

namespace {
D2D1_COLOR_F Mix(const D2D1_COLOR_F& color, float alpha) { return D2D1::ColorF(color.r, color.g, color.b, alpha); }

void Fill(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& r, float radius, const D2D1_COLOR_F& color) {
    b->SetColor(color);
    c->FillRoundedRectangle(ui::RoundedRect(r, radius), b);
}
} // namespace

bool TourWindow::Impl::Format(ComPtr<IDWriteTextFormat>& out, const wchar_t* font, float size, DWRITE_FONT_WEIGHT weight) {
    if (FAILED(dwrite->CreateTextFormat(font, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                        out.GetAddressOf())))
        return false;
    out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return true;
}

void TourWindow::Impl::Text(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, IDWriteTextFormat* f, const std::wstring& s,
                            const D2D1_RECT_F& r, const D2D1_COLOR_F& color, DWRITE_TEXT_ALIGNMENT align) {
    b->SetColor(color);
    f->SetTextAlignment(align);
    c->DrawText(s.c_str(), static_cast<UINT32>(s.size()), f, r, b, D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// Finishing and skipping are the same: the tour is marked as done and goes away. Nothing else is written.
void TourWindow::Impl::Done() {
    settings->ChangeBool("tour.done", true);
    held = nullptr;
    ShowWindow(hwnd, SW_HIDE);
}

// The dock as it would look: the app icons at the chosen size, one grown under the pointer when magnifying.
void TourWindow::Impl::PaintDock(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& area, float scale) {
    if (!settings->Bool("dock.enabled")) {
        Text(c, b, body.Get(), Tr(L"Off"), area, th::TextDim, DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }
    const float size = static_cast<float>(settings->Int("dock.size")) * scale;
    const float big = settings->Bool("dock.magnify") ? size * (1.0f + (static_cast<float>(settings->Int("dock.magnify_amount")) / 100.0f - 1.0f) * 0.5f) : size;
    constexpr int kApps = 5;
    const bool separator = settings->Bool("dock.separator");
    const bool trash = settings->Bool("dock.trash");
    const float gap = 6.0f;
    const float inner = (kApps - 1) * size + big + (kApps - 1) * gap + (separator ? 14.0f : 0.0f) + (trash ? gap + size : 0.0f);
    const float height = big + 12.0f;
    const float left = (area.left + area.right - inner) / 2 - 8;
    const float bottom = area.bottom;
    Fill(c, b, D2D1::RectF(left, bottom - height, left + inner + 16, bottom), 12, th::BarBg);
    b->SetColor(Mix(th::Ink, 0.15f));
    c->DrawRoundedRectangle(ui::RoundedRect(D2D1::RectF(left + 0.5f, bottom - height + 0.5f, left + inner + 15.5f, bottom - 0.5f), 12), b, 1.0f);
    float x = left + 8;
    for (int i = 0; i < kApps; ++i) {
        const float s = i == 1 ? big : size;
        Fill(c, b, D2D1::RectF(x, bottom - 6 - s, x + s, bottom - 6), s * 0.28f, i % 2 == 0 ? th::Accent : Mix(th::Ink, 0.45f));
        x += s + gap;
        if (separator && i == 2) {
            b->SetColor(Mix(th::Ink, 0.25f));
            c->FillRectangle(D2D1::RectF(x - 1, bottom - 6 - size, x, bottom - 6), b);
            x += 14.0f - gap;
        }
    }
    if (trash) Fill(c, b, D2D1::RectF(x, bottom - 6 - size, x + size, bottom - 6), size * 0.28f, Mix(th::Ink, 0.22f));
}

// The expanded island: its tabs (only the ones that are on) and a line of what is playing.
void TourWindow::Impl::PaintIsland(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& area) {
    if (!settings->Bool("island.enabled")) {
        Text(c, b, body.Get(), Tr(L"Off"), area, th::TextDim, DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }
    const float mid = (area.left + area.right) / 2;
    const D2D1_RECT_F panel = D2D1::RectF(mid - 170, area.top, mid + 170, area.bottom);
    Fill(c, b, panel, 18, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.88f));
    float x = panel.left + 18;
    int shown = 0;
    for (const char* key : {"island.media", "island.weather", "island.timers", "island.clipboard", "island.wallpaper"}) {
        if (!settings->Bool(key)) continue;
        Fill(c, b, D2D1::RectF(x, panel.top + 10, x + 30, panel.top + 18), 4, shown++ == 0 ? th::Accent : D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.28f));
        x += 38;
    }
    Fill(c, b, D2D1::RectF(panel.left + 18, panel.top + 28, panel.left + 150, panel.top + 34), 3, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.7f));
    Fill(c, b, D2D1::RectF(panel.left + 18, panel.top + 40, panel.left + 100, panel.top + 45), 2.5f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.3f));
}

// The Spotlight box and an explorer window; each is dim when its shortcut is left to Windows.
void TourWindow::Impl::PaintSearch(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& area) {
    const float mid = (area.left + area.right) / 2;
    const float top = area.top + 10;
    const bool spotlight = settings->Bool("spotlight.win_key");
    const bool explorer = settings->Bool("explorer.win_e");
    const D2D1_RECT_F box = D2D1::RectF(mid - 290, top + 16, mid - 20, top + 56);
    Fill(c, b, box, 14, Mix(th::BarBg, spotlight ? 1.0f : 0.45f));
    Text(c, b, body.Get(), Tr(L"Spotlight"), D2D1::RectF(box.left + 16, box.top, box.right - 8, box.bottom), Mix(th::Text, spotlight ? 0.6f : 0.3f));
    const D2D1_RECT_F window = D2D1::RectF(mid + 20, top, mid + 290, area.bottom - 4);
    Fill(c, b, window, 10, Mix(th::BarBg, explorer ? 1.0f : 0.45f));
    Fill(c, b, D2D1::RectF(window.left, window.top, window.right, window.top + 22), 10, Mix(th::Ink, explorer ? 0.10f : 0.04f));
    for (int i = 0; i < 3; ++i) {
        const float y = window.top + 34 + i * 16;
        Fill(c, b, D2D1::RectF(window.left + 14, y, window.left + 70, y + 6), 3, Mix(th::Ink, explorer ? 0.4f : 0.15f));
        Fill(c, b, D2D1::RectF(window.left + 90, y, window.right - 20 - i * 30, y + 6), 3, Mix(th::Ink, explorer ? 0.2f : 0.08f));
    }
}

// The preview card of a step: the piece the step is about, drawn from the real settings and theme.
void TourWindow::Impl::PaintPreview(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const D2D1_RECT_F& card) {
    Fill(c, b, card, 12, th::GroupBg);
    std::vector<int> icons = core::ParseSystemIcons(settings->Text("bar.icons"));
    if (icons.empty()) icons = core::ParseSystemIcons(core::DefaultSystemIcons());
    const float l = card.left + 12, r = card.right - 12;
    const auto bar = [&](float top) { PaintBarPreview(c, b, icon.Get(), fine.Get(), *settings, D2D1::RectF(l, top, r, top + 56), icons); };
    switch (Current()) {
    case TourStep::Bar: bar(card.top + 37); break;
    case TourStep::Dock: PaintDock(c, b, D2D1::RectF(l, card.top + 12, r, card.bottom - 14), 0.7f); break;
    case TourStep::Island:
        bar(card.top + 8);
        PaintIsland(c, b, D2D1::RectF(l, card.top + 72, r, card.bottom - 10));
        break;
    case TourStep::Search: PaintSearch(c, b, D2D1::RectF(l, card.top + 6, r, card.bottom - 6)); break;
    default:
        bar(card.top + 8);
        PaintDock(c, b, D2D1::RectF(l, card.top + 72, r, card.bottom - 10), 0.45f);
        break;
    }
}

// One setting as a row: a switch, a slider, a line of chips for a choice, or the bar's icons as chips.
void TourWindow::Impl::PaintRow(ID2D1DeviceContext* c, ID2D1SolidColorBrush* b, const core::SettingDef& def, const D2D1_RECT_F& r) {
    const std::string key = def.key;
    Fill(c, b, r, 10, th::GroupBg);
    const std::wstring label = Lookup(kLabels, std::size(kLabels), key);
    const bool lined = def.kind == core::SettingKind::Choice || key == "bar.icons"; // the name on top, the chips under it
    Text(c, b, body.Get(), label, lined ? D2D1::RectF(r.left + 16, r.top + 4, r.right - 16, r.top + 28) : D2D1::RectF(r.left + 16, r.top, r.right - 230, r.bottom), th::Text);

    // A row of chips across `area`, `columns` to a line: `on` marks the chosen ones, `press` is what a chip does.
    const auto chips = [&](const D2D1_RECT_F& area, size_t count, size_t columns, const std::function<std::wstring(size_t)>& name,
                           const std::function<bool(size_t)>& on, const std::function<void(size_t)>& press) {
        const float gap = 6.0f;
        const float width = (area.right - area.left - gap * (static_cast<float>(columns) - 1)) / static_cast<float>(columns);
        for (size_t i = 0; i < count; ++i) {
            const float x = area.left + static_cast<float>(i % columns) * (width + gap);
            const float y = area.top + static_cast<float>(i / columns) * 36.0f;
            const D2D1_RECT_F chip = D2D1::RectF(x, y, x + width, y + 32);
            Fill(c, b, chip, 8, on(i) ? th::Accent : Mix(th::Ink, 0.10f));
            Text(c, b, fine.Get(), name(i), chip, on(i) ? th::BarBg : th::Text, DWRITE_TEXT_ALIGNMENT_CENTER);
            hits.push_back({chip, [press, i](float) { press(i); }});
        }
    };
    const D2D1_RECT_F area = D2D1::RectF(r.left + 12, r.top + 32, r.right - 12, r.bottom);

    if (key == "bar.icons") {
        const auto shown = [this] {
            std::vector<int> list = core::ParseSystemIcons(settings->Text("bar.icons"));
            return list.empty() ? core::ParseSystemIcons(core::DefaultSystemIcons()) : list;
        };
        chips(
            area, core::kSystemItemCount, 4, [](size_t i) { return Tr(BarIconLabel(static_cast<int>(i))); },
            [shown](size_t i) {
                const std::vector<int> list = shown();
                return std::find(list.begin(), list.end(), static_cast<int>(i)) != list.end();
            },
            [this, shown](size_t i) {
                std::vector<int> list = shown();
                const bool show = std::find(list.begin(), list.end(), static_cast<int>(i)) == list.end();
                if (core::SetSystemIconShown(list, static_cast<int>(i), show)) settings->Change("bar.icons", core::SerializeSystemIcons(list));
            });
    } else if (def.kind == core::SettingKind::Choice) {
        std::vector<std::string> values;
        for (std::string_view rest = def.choices;;) {
            const size_t bar = rest.find('|');
            values.emplace_back(rest.substr(0, bar));
            if (bar == std::string_view::npos) break;
            rest.remove_prefix(bar + 1);
        }
        const std::string current = settings->Text(key);
        chips(
            area, values.size(), values.size(), [values](size_t i) { return Lookup(kChoices, std::size(kChoices), values[i]); },
            [values, current](size_t i) { return values[i] == current; },
            [this, values, key](size_t i) { settings->Change(key, values[i]); });
    } else if (def.kind == core::SettingKind::Int) {
        const int value = std::clamp(settings->Int(key), def.min, def.max);
        const float cy = (r.top + r.bottom) / 2;
        const D2D1_RECT_F track = D2D1::RectF(r.right - 16 - 190, cy - 2, r.right - 16 - 62, cy + 2);
        const float knobX = track.left + (track.right - track.left) * static_cast<float>(value - def.min) / static_cast<float>(def.max - def.min);
        Fill(c, b, track, 2, Mix(th::Ink, 0.18f));
        Fill(c, b, D2D1::RectF(track.left, track.top, knobX, track.bottom), 2, th::Accent);
        b->SetColor(th::Text);
        c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, cy), 8, 8), b);
        b->SetColor(th::Accent);
        c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(knobX, cy), 4.5f, 4.5f), b);
        Text(c, b, body.Get(), std::to_wstring(value) + L" " + L"px", D2D1::RectF(track.right + 10, r.top, r.right - 12, r.bottom), th::TextDim, DWRITE_TEXT_ALIGNMENT_TRAILING);
        Hit hit{D2D1::RectF(track.left - 8, cy - 16, track.right + 8, cy + 16)};
        hit.drag = true;
        hit.act = [this, key, def, track](float x) {
            const float fraction = std::clamp((x - track.left) / (track.right - track.left), 0.0f, 1.0f);
            const int next = def.min + static_cast<int>(std::lround(fraction * static_cast<float>(def.max - def.min)));
            if (next != settings->Int(key)) settings->Change(key, std::to_string(next));
        };
        hits.push_back(hit);
    } else {
        const bool on = settings->Bool(key);
        const D2D1_RECT_F t = D2D1::RectF(r.right - 16 - 40, r.top + 10, r.right - 16, r.top + 30);
        // Fixed radii, as in the settings window: the scaled ones bend the ends of a 20 DIP track into ovals.
        b->SetColor(on ? th::Accent : Mix(th::Ink, 0.18f));
        c->FillRoundedRectangle(D2D1::RoundedRect(t, 6, 6), b);
        const float knob = on ? t.right - 10 : t.left + 10;
        const float cy = (t.top + t.bottom) / 2;
        b->SetColor(on ? th::Text : th::TextDim);
        c->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(knob - 6, cy - 6, knob + 6, cy + 6), 4, 4), b);
        hits.push_back({r, [this, key, on](float) { settings->ChangeBool(key, !on); }});
    }
}

void TourWindow::Impl::Paint() {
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
    surface.Draw(*device, [&](ID2D1DeviceContext* c, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> brush;
        c->CreateSolidColorBrush(th::BarBg, brush.GetAddressOf());
        if (!brush) return;
        ID2D1SolidColorBrush* b = brush.Get();
        c->Clear(th::BarBg);

        const TourStep which = Current();
        const bool last = step + 1 == static_cast<int>(core::TourSteps().size());
        std::wstring heading, blurb;
        switch (which) {
        case TourStep::Welcome:
            heading = Tr(L"Welcome to Bruma");
            blurb = Tr(L"Let's set Bruma up your way. Every choice applies right away, and you can change it later in Settings.");
            break;
        case TourStep::Bar:
            heading = Tr(L"Bar");
            blurb = Tr(L"The bar sits at the top of the screen. Choose what it shows.");
            break;
        case TourStep::Dock:
            heading = Tr(L"Dock");
            blurb = Tr(L"The dock holds your pinned and running apps. Showing or hiding it applies after restarting Bruma.");
            break;
        case TourStep::Island:
            heading = Tr(L"Island");
            blurb = Tr(L"The island in the middle of the bar shows notices, music and more. Its tabs apply after restarting Bruma.");
            break;
        case TourStep::Search:
            heading = Tr(L"Spotlight and Explorer");
            blurb = Tr(L"Choose which Windows shortcuts Bruma takes over.");
            break;
        case TourStep::Appearance:
            heading = Tr(L"Appearance");
            blurb = Tr(L"Pick the look. The preview changes as you choose.");
            break;
        case TourStep::Finish:
            heading = Tr(L"All set");
            blurb = Tr(L"Bruma can start when you sign in. You can open this tour again from Settings.");
            break;
        }
        Text(c, b, title.Get(), heading, D2D1::RectF(kPad, kCaption - 2, width - kPad - 40, kCaption + 40), th::Text);
        Text(c, b, note.Get(), blurb, D2D1::RectF(kPad, kCaption + 44, width - kPad, kPreviewTop - 6), th::TextDim);
        PaintPreview(c, b, D2D1::RectF(kPad, kPreviewTop, width - kPad, kPreviewTop + kPreviewHeight));

        float y = kRowsTop;
        for (const char* key : core::TourKeys(which)) {
            const core::SettingDef* def = core::FindSetting(key);
            if (!def) continue;
            const float pitch = RowPitch(*def);
            PaintRow(c, b, *def, D2D1::RectF(kPad, y, width - kPad, y + pitch - 4));
            y += pitch;
        }
        if (last) { // the summary: what the main pieces are set to
            for (const char* key : {"dock.enabled", "island.enabled", "spotlight.win_key", "explorer.win_e"}) {
                Text(c, b, body.Get(), Lookup(kLabels, std::size(kLabels), key), D2D1::RectF(kPad + 16, y, width - kPad - 120, y + 26), th::TextDim);
                Text(c, b, body.Get(), settings->Bool(key) ? Tr(L"On") : Tr(L"Off"), D2D1::RectF(width - kPad - 120, y, width - kPad - 16, y + 26),
                     settings->Bool(key) ? th::Accent : th::TextDim, DWRITE_TEXT_ALIGNMENT_TRAILING);
                y += 26;
            }
        }

        // The buttons: one that goes back (or skips, on the first step), the step dots, and the way on.
        const float navTop = height - 24.0f - kNavHeight;
        const auto button = [&](float left, float w, const std::wstring& name, bool primary, std::function<void(float)> act) {
            const D2D1_RECT_F r = D2D1::RectF(left, navTop, left + w, navTop + kNavHeight);
            Fill(c, b, r, 8, primary ? th::Accent : Mix(th::Ink, 0.10f));
            Text(c, b, body.Get(), name, r, primary ? th::BarBg : th::Text, DWRITE_TEXT_ALIGNMENT_CENTER);
            hits.push_back({r, std::move(act)});
        };
        const float right = width - kPad;
        const bool first = step == 0;
        if (first) button(kPad, 220, Tr(L"Skip and use the defaults"), false, [this](float) { Done(); });
        else button(kPad, 90, Tr(L"Back"), false, [this](float) { --step; });
        button(right - 110, 110, last ? Tr(L"Finish") : Tr(L"Next"), true, [this, last](float) {
            if (last) Done();
            else ++step;
        });
        if (!first && !last) button(right - 110 - 10 - 90, 90, Tr(L"Skip"), false, [this](float) { Done(); });
        const float count = static_cast<float>(core::TourSteps().size());
        for (int i = 0; i < static_cast<int>(count); ++i) {
            b->SetColor(i == step ? th::Accent : Mix(th::Ink, 0.25f));
            c->FillEllipse(D2D1::Ellipse(D2D1::Point2F(width / 2 + (static_cast<float>(i) - (count - 1) / 2) * 16, navTop + kNavHeight / 2), i == step ? 4.0f : 3.0f, i == step ? 4.0f : 3.0f), b);
        }

        // The window's close button, in the corner: closing is skipping.
        const float margin = (kCaption - kCloseSize) / 2;
        closeRect = D2D1::RectF(width - margin - kCloseSize, margin, width - margin, margin + kCloseSize);
        icon->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        b->SetColor(th::TextDim);
        c->DrawText(th::glyph::Dismiss, 1, icon.Get(), closeRect, b);
        hits.push_back({closeRect, [this](float) { Done(); }});

        b->SetColor(Mix(th::Ink, 0.10f)); // a hairline so the window reads against any wallpaper
        c->DrawRoundedRectangle(ui::RoundedRect(D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f), 8), b, 1.0f);
    });
}

LRESULT CALLBACK TourWindow::Impl::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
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
        const D2D1_RECT_F& close = self->closeRect;
        const bool onClose = x >= close.left && x < close.right && y >= close.top && y < close.bottom;
        return y >= 0 && y < kCaption && !onClose ? HTCAPTION : HTCLIENT;
    }
    case WM_LBUTTONDOWN: {
        float x, y;
        dip(lParam, x, y);
        for (auto it = self->hits.rbegin(); it != self->hits.rend(); ++it) {
            if (!(x >= it->rect.left && x < it->rect.right && y >= it->rect.top && y < it->rect.bottom)) continue;
            const auto act = it->act; // a copy: the press may repaint, which rebuilds the list
            if (it->drag) {
                self->held = act;
                SetCapture(window);
            }
            act(x);
            if (IsWindowVisible(window)) self->Paint();
            break;
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (self->held) {
            float x, y;
            dip(lParam, x, y);
            self->held(x);
            self->Paint();
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        self->held = nullptr;
        if (message == WM_LBUTTONUP && GetCapture() == window) ReleaseCapture();
        return 0;
    case WM_CLOSE:
        self->Done();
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

TourWindow::TourWindow() : impl_(std::make_unique<Impl>()) {}
TourWindow::~TourWindow() = default;

bool TourWindow::Start(HINSTANCE instance, gfx::Device& device, platform::SettingsStore& settings) {
    if (impl_->hwnd) return true;
    impl_->device = &device;
    impl_->settings = &settings;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(impl_->dwrite.GetAddressOf()))) ||
        !impl_->Format(impl_->body, th::UiFont, 13.5f, DWRITE_FONT_WEIGHT_NORMAL) ||
        !impl_->Format(impl_->fine, th::UiFont, 11.5f, DWRITE_FONT_WEIGHT_NORMAL) ||
        !impl_->Format(impl_->title, th::UiFont, 24.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD) ||
        !impl_->Format(impl_->icon, th::IconFont, 15.0f, DWRITE_FONT_WEIGHT_NORMAL) ||
        !impl_->Format(impl_->note, th::UiFont, 13.5f, DWRITE_FONT_WEIGHT_NORMAL)) {
        return false;
    }
    impl_->note->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    impl_->note->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    impl_->icon->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = Impl::WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    const float k = GetDpiForSystem() / 96.0f;
    // No system title bar, like the settings window: the top strip is drawn here (see WM_NCHITTEST).
    const DWORD style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_SYSMENU;
    const int w = static_cast<int>(kWidth * k), h = static_cast<int>(kHeight * k);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    impl_->hwnd = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, kClassName, Tr(L"Welcome to Bruma"), style,
                                  work.left + (work.right - work.left - w) / 2, work.top + (work.bottom - work.top - h) / 2, w, h,
                                  nullptr, nullptr, instance, impl_.get());
    if (!impl_->hwnd) return false;
    const int round = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(impl_->hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
    return true;
}

void TourWindow::Open() {
    if (!impl_->hwnd) return;
    impl_->step = 0;
    impl_->held = nullptr;
    SetWindowTextW(impl_->hwnd, Tr(L"Welcome to Bruma"));
    const BOOL dark = th::IsLight() ? FALSE : TRUE;
    DwmSetWindowAttribute(impl_->hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    ShowWindow(impl_->hwnd, SW_SHOW);
    SetWindowPos(impl_->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    platform::BringToFront(impl_->hwnd);
    impl_->Paint();
}

void TourWindow::Stop() {
    if (!impl_->hwnd) return;
    impl_->surface.Detach(*impl_->device);
    DestroyWindow(impl_->hwnd);
    impl_->hwnd = nullptr;
}

} // namespace bruma::shell

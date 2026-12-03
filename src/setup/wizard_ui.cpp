#include "setup/wizard_ui.h"

#include <windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <thread>

#include "core/i18n.h"
#include "core/paths.h"
#include "ui/theme.h"

namespace bruma::setup {
namespace {

using bruma::core::i18n::Format;
using bruma::core::i18n::Tr;
using bruma::core::i18n::TrMark;
using Microsoft::WRL::ComPtr;
namespace theme = bruma::ui::theme;

constexpr float kSidebar = 220.0f;
constexpr float kBottom = 64.0f;
constexpr float kPad = 40.0f;
constexpr float kButtonH = 36.0f;

D2D1_RECT_F Rect(float l, float t, float r, float b) { return D2D1::RectF(l, t, r, b); }
D2D1_COLOR_F WithAlpha(D2D1_COLOR_F c, float a) {
    c.a = a;
    return c;
}
// The label on an accent-coloured button: dark on a light accent, white on a dark one.
D2D1_COLOR_F OnColor(D2D1_COLOR_F c) {
    const float luminance = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
    return luminance > 0.45f ? D2D1::ColorF(0x0E1A22) : D2D1::ColorF(0xFFFFFF);
}

struct Pen {
    const Gfx& gfx;
    ID2D1RenderTarget* rt;

    ComPtr<ID2D1SolidColorBrush> Brush(D2D1_COLOR_F c) const {
        ComPtr<ID2D1SolidColorBrush> brush;
        rt->CreateSolidColorBrush(c, brush.GetAddressOf());
        return brush;
    }
    void Fill(D2D1_RECT_F r, float radius, D2D1_COLOR_F c) const {
        rt->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), Brush(c).Get());
    }
    void Stroke(D2D1_RECT_F r, float radius, D2D1_COLOR_F c, float width) const {
        rt->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), Brush(c).Get(), width);
    }
    void Disc(float x, float y, float radius, D2D1_COLOR_F c) const {
        rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius), Brush(c).Get());
    }
    void Ring(float x, float y, float radius, D2D1_COLOR_F c, float width) const {
        rt->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius), Brush(c).Get(), width);
    }
    void Line(float x0, float y0, float x1, float y1, D2D1_COLOR_F c, float width) const {
        rt->DrawLine(D2D1::Point2F(x0, y0), D2D1::Point2F(x1, y1), Brush(c).Get(), width);
    }
    // A tick centred on (x, y), `size` wide.
    void Tick(float x, float y, float size, D2D1_COLOR_F c, float width) const {
        Line(x - size * 0.45f, y, x - size * 0.12f, y + size * 0.32f, c, width);
        Line(x - size * 0.12f, y + size * 0.32f, x + size * 0.48f, y - size * 0.38f, c, width);
    }

    ComPtr<IDWriteTextFormat> TextFormat(float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align) const {
        ComPtr<IDWriteTextFormat> format;
        gfx.write->CreateTextFormat(theme::UiFont, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                    format.GetAddressOf());
        if (format) {
            format->SetTextAlignment(align);
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
        }
        return format;
    }
    void Text(const std::wstring& s, D2D1_RECT_F r, float size, D2D1_COLOR_F c, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_REGULAR,
              DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING, bool centerV = false) const {
        const ComPtr<IDWriteTextFormat> format = TextFormat(size, weight, align);
        if (!format) return;
        if (centerV) format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        rt->DrawTextW(s.c_str(), static_cast<UINT32>(s.size()), format.Get(), r, Brush(c).Get(), D2D1_DRAW_TEXT_OPTIONS_NONE);
    }
    // How tall `s` is when wrapped to `width`.
    float Height(const std::wstring& s, float width, float size, DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_REGULAR) const {
        const ComPtr<IDWriteTextFormat> format = TextFormat(size, weight, DWRITE_TEXT_ALIGNMENT_LEADING);
        ComPtr<IDWriteTextLayout> layout;
        float height = size * 1.4f;
        if (format && SUCCEEDED(gfx.write->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), format.Get(), width, 2000.0f, layout.GetAddressOf()))) {
            DWRITE_TEXT_METRICS metrics{};
            if (SUCCEEDED(layout->GetMetrics(&metrics))) height = metrics.height;
        }
        return height;
    }
};

// The icon of BrumaSetup.exe (setup.rc, resource 1) as a bitmap of this render target, or null.
ComPtr<ID2D1Bitmap> LoadLogo(const Gfx& gfx, ID2D1RenderTarget* rt) {
    ComPtr<ID2D1Bitmap> bitmap;
    HICON icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 128, 128, LR_DEFAULTCOLOR));
    if (!icon) return bitmap;
    ComPtr<IWICBitmap> source;
    ComPtr<IWICFormatConverter> converter; // an icon is straight-alpha BGRA, and Direct2D wants it premultiplied
    if (SUCCEEDED(gfx.wic->CreateBitmapFromHICON(icon, source.GetAddressOf())) && SUCCEEDED(gfx.wic->CreateFormatConverter(converter.GetAddressOf())) &&
        SUCCEEDED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        rt->CreateBitmapFromWicBitmap(converter.Get(), bitmap.GetAddressOf());
    }
    DestroyIcon(icon);
    return bitmap;
}

struct Button {
    D2D1_RECT_F rect;
    int id;
    std::wstring label;
    bool primary;
    bool enabled;
    bool danger;
};

} // namespace

bool CreateGfx(Gfx& gfx) {
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, gfx.d2d.GetAddressOf()))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(gfx.write.GetAddressOf())))) return false;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(gfx.wic.GetAddressOf())));
}

bool SystemIsLight() {
    DWORD value = 1;
    DWORD size = sizeof(value);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD,
                 nullptr, &value, &size);
    return value != 0;
}

void Paint(const Gfx& gfx, ID2D1RenderTarget* rt, const View& view, std::vector<Hit>& hits, int hover, int focus) {
    hits.clear();
    const Pen pen{gfx, rt};
    const auto add = [&](D2D1_RECT_F r, int id) { hits.push_back({r, id}); };
    const D2D1_COLOR_F dim = theme::TextDim;
    const D2D1_COLOR_F ink = theme::Text;
    const D2D1_COLOR_F accent = theme::Accent;
    const float left = kSidebar + kPad;
    const float right = kWidth - kPad;
    const float width = right - left;

    rt->BeginDraw();
    rt->Clear(theme::BarBg);

    // ---- sidebar
    pen.Fill(Rect(0, 0, kSidebar, kHeight), 0, theme::GroupBg);
    pen.Line(kSidebar, 0, kSidebar, kHeight, theme::Overlay(0.08f), 1);
    if (const ComPtr<ID2D1Bitmap> logo = LoadLogo(gfx, rt)) { // the icon has square opaque corners: round them
        ComPtr<ID2D1BitmapBrush> brush;
        const D2D1_SIZE_F size = logo->GetSize();
        if (SUCCEEDED(rt->CreateBitmapBrush(logo.Get(), brush.GetAddressOf()))) {
            brush->SetTransform(D2D1::Matrix3x2F::Scale(48.0f / size.width, 48.0f / size.height) * D2D1::Matrix3x2F::Translation(28, 28));
            rt->FillRoundedRectangle(D2D1::RoundedRect(Rect(28, 28, 76, 76), 11, 11), brush.Get());
        }
    }
    pen.Text(L"Bruma", Rect(88, 30, kSidebar - 12, 56), 20, ink, DWRITE_FONT_WEIGHT_SEMI_BOLD);
    if (!view.version.empty()) pen.Text(Format(Tr(L"Version {0}"), {view.version}), Rect(88, 56, kSidebar - 12, 76), 12, dim);

    if (view.page != Page::Home) {
        const std::vector<Page> steps = core::setup::Sequence(view.flow);
        const int current = core::setup::StepIndex(view.flow, view.page);
        const bool finished = view.page == Page::Done && view.ok;
        float y = 124;
        for (int i = 0; i < static_cast<int>(steps.size()); ++i, y += 38) {
            const bool done = i < current || (finished && i == current);
            const bool active = i == current && !done;
            const float cx = 38, cy = y + 11;
            if (i + 1 < static_cast<int>(steps.size())) pen.Line(cx, cy + 9, cx, cy + 29, theme::Overlay(0.16f), 1.5f);
            if (done) {
                pen.Disc(cx, cy, 8, accent);
                pen.Tick(cx, cy - 1, 9, OnColor(accent), 1.8f);
            } else if (active) {
                pen.Ring(cx, cy, 7.5f, accent, 2);
                pen.Disc(cx, cy, 3, accent);
            } else {
                pen.Ring(cx, cy, 7.5f, theme::Overlay(0.28f), 1.5f);
            }
            const std::wstring label = Tr(core::setup::StepLabel(view.flow, steps[i]));
            pen.Text(label, Rect(58, y, kSidebar - 12, y + 22), 14, active || done ? ink : dim,
                     active ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_LEADING, true);
        }
    }

    // ---- content
    float y = 52;
    const auto title = [&](const std::wstring& text) {
        const float h = pen.Height(text, width, 24, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        pen.Text(text, Rect(left, y, right, y + h), 24, ink, DWRITE_FONT_WEIGHT_SEMI_BOLD);
        y += h + 14;
    };
    const auto body = [&](const std::wstring& text, float size, D2D1_COLOR_F color) {
        const float h = pen.Height(text, width, size);
        pen.Text(text, Rect(left, y, right, y + h), size, color);
        y += h + 14;
    };

    switch (view.page) {
    case Page::Welcome:
        title(Tr(L"Welcome to Bruma"));
        body(Format(Tr(L"This installs Bruma {0} for your account. No administrator is needed."), {view.version}), 14, ink);
        body(Format(Tr(L"Location: {0}"), {view.dir}), 12, dim);
        break;
    case Page::Options: {
        title(Tr(L"Options"));
        body(Tr(L"Choose what Bruma sets up for you."), 14, dim);
        y += 6;
        struct Row {
            const wchar_t* text;
            const wchar_t* hint;
            bool on;
        };
        const Row rows[] = {{TrMark(L"Start Bruma when I sign in"), nullptr, view.choices.startWithWindows},
                            {TrMark(L"Use Bruma's file explorer"), TrMark(L"Win+E, Show in folder and the Open and Save dialogs"), view.choices.useExplorer},
                            {TrMark(L"Open Bruma when finished"), nullptr, view.choices.openWhenDone}};
        for (int i = 0; i < 3; ++i, y += 62) {
            const D2D1_RECT_F row = Rect(left - 12, y, right, y + 54);
            const int id = kOptionBase + i;
            if (hover == id) pen.Fill(row, 8, theme::Overlay(0.05f));
            const D2D1_RECT_F box = Rect(left, y + 17, left + 20, y + 37);
            if (rows[i].on) {
                pen.Fill(box, 5, accent);
                pen.Tick(left + 10, y + 26.5f, 12, OnColor(accent), 2);
            } else {
                pen.Stroke(box, 5, theme::Overlay(0.45f), 1.5f);
            }
            const float top = rows[i].hint ? y + 8 : y + 17;
            pen.Text(Tr(rows[i].text), Rect(left + 34, top, right, top + 22), 14, ink);
            if (rows[i].hint) pen.Text(Tr(rows[i].hint), Rect(left + 34, top + 22, right, top + 40), 12, dim);
            add(row, id);
        }
        break;
    }
    case Page::Home: {
        title(Tr(L"What would you like to do?"));
        body(Format(Tr(L"Bruma {0} is installed on this computer."), {view.installedVersion}), 14, dim);
        y += 6;
        const std::wstring titles[2] = {view.version.empty() ? Tr(L"Update") : Format(Tr(L"Update to {0}"), {view.version}), Tr(L"Uninstall")};
        const std::wstring hints[2] = {Tr(L"Replaces the program files and keeps your settings."),
                                       Tr(L"Removes Bruma from this computer and keeps your settings.")};
        for (int i = 0; i < 2; ++i, y += 96) {
            const D2D1_RECT_F card = Rect(left, y, right, y + 84);
            const int id = kHomeBase + i;
            const bool on = view.homeSelection == i;
            pen.Fill(card, 12, on ? WithAlpha(accent, 0.16f) : theme::Overlay(hover == id ? 0.08f : 0.04f));
            pen.Stroke(card, 12, on ? accent : theme::Overlay(0.12f), on ? 2.0f : 1.0f);
            const float cx = left + 28, cy = y + 42;
            if (on) {
                pen.Disc(cx, cy, 9, accent);
                pen.Disc(cx, cy, 3.5f, OnColor(accent));
            } else {
                pen.Ring(cx, cy, 9, theme::Overlay(0.4f), 1.5f);
            }
            pen.Text(titles[i], Rect(left + 54, y + 16, right - 16, y + 40), 15, ink, DWRITE_FONT_WEIGHT_SEMI_BOLD);
            pen.Text(hints[i], Rect(left + 54, y + 42, right - 16, y + 72), 12, dim);
            add(card, id);
        }
        break;
    }
    case Page::Confirm:
        title(Tr(L"Remove Bruma?"));
        body(Tr(L"Your settings are kept, so installing again finds them as you left them."), 14, dim);
        break;
    case Page::Working: {
        title(view.flow == Flow::Uninstall ? Tr(L"Removing Bruma") : Tr(L"Installing Bruma"));
        body(view.status, 14, dim);
        y += 4;
        const D2D1_RECT_F track = Rect(left, y, right, y + 6);
        pen.Fill(track, 3, theme::Overlay(0.12f));
        const float filled = width * static_cast<float>(std::clamp(view.percent, 0, 100)) / 100.0f;
        if (filled > 0) pen.Fill(Rect(left, y, left + std::max(filled, 6.0f), y + 6), 3, accent);
        pen.Text(std::to_wstring(std::clamp(view.percent, 0, 100)) + L"%", Rect(left, y + 14, right, y + 34), 12, dim);
        break;
    }
    case Page::Done: {
        const D2D1_COLOR_F mark = view.ok ? accent : theme::Danger;
        pen.Disc(left + 28, y + 28, 28, mark);
        if (view.ok) {
            pen.Tick(left + 28, y + 27, 26, OnColor(mark), 3.2f);
        } else {
            pen.Line(left + 18, y + 18, left + 38, y + 38, D2D1::ColorF(0xFFFFFF), 3.2f);
            pen.Line(left + 38, y + 18, left + 18, y + 38, D2D1::ColorF(0xFFFFFF), 3.2f);
        }
        y += 76;
        if (!view.ok) {
            title(Tr(L"Setup could not finish"));
            body(view.error, 14, ink);
            if (!view.logPath.empty()) body(Format(Tr(L"Details: {0}"), {view.logPath}), 12, dim);
        } else if (view.flow == Flow::Uninstall) {
            title(Tr(L"Bruma was removed. Your settings were kept."));
        } else {
            title(view.version.empty() ? Tr(L"Bruma is installed.") : Format(Tr(L"Bruma {0} is installed."), {view.version})); // an update from the network does not know it yet
        }
        break;
    }
    }

    // ---- buttons
    Page back = view.page;
    const bool canBack = core::setup::Back(view.flow, view.chooser, back);
    std::wstring label = Tr(L"Continue");
    bool danger = false;
    bool primaryEnabled = true;
    switch (view.page) {
    case Page::Options: label = Tr(L"Install"); break;
    case Page::Confirm: label = Tr(L"Uninstall"); danger = true; break;
    case Page::Working: primaryEnabled = false; break;
    case Page::Done: label = Tr(L"Close"); break;
    default: break;
    }
    const float top = kHeight - kBottom + (kBottom - kButtonH) / 2;
    std::vector<Button> buttons;
    buttons.push_back({Rect(right - 120, top, right, top + kButtonH), kContinue, label, true, primaryEnabled, danger});
    if (canBack) buttons.push_back({Rect(right - 120 - 12 - 96, top, right - 132, top + kButtonH), kBack, Tr(L"Back"), false, true, false});
    for (const Button& b : buttons) {
        const bool hot = hover == b.id && b.enabled;
        if (b.primary) {
            const D2D1_COLOR_F fill = b.danger ? theme::Danger : accent;
            pen.Fill(b.rect, 8, b.enabled ? fill : WithAlpha(fill, 0.35f));
            if (hot) pen.Fill(b.rect, 8, D2D1::ColorF(1, 1, 1, 0.14f));
            pen.Text(b.label, b.rect, 14, b.enabled ? OnColor(fill) : WithAlpha(OnColor(fill), 0.7f), DWRITE_FONT_WEIGHT_SEMI_BOLD,
                     DWRITE_TEXT_ALIGNMENT_CENTER, true);
        } else {
            pen.Fill(b.rect, 8, theme::Overlay(hot ? 0.14f : 0.08f));
            pen.Text(b.label, b.rect, 14, ink, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_CENTER, true);
        }
        if (b.enabled) add(b.rect, b.id);
    }

    // ---- keyboard focus
    for (const Hit& h : hits) {
        if (h.id != focus) continue;
        D2D1_RECT_F r = h.rect;
        r.left -= 3, r.top -= 3, r.right += 3, r.bottom += 3;
        pen.Stroke(r, 10, accent, 2);
    }
    rt->EndDraw();
}

namespace {

bool SavePng(const Gfx& gfx, IWICBitmap* bitmap, UINT width, UINT height, const std::wstring& path) {
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(gfx.wic->CreateStream(stream.GetAddressOf())) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    if (FAILED(gfx.wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) || FAILED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) ||
        FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(width, height))) {
        return false;
    }
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppPBGRA;
    frame->SetPixelFormat(&format);
    return SUCCEEDED(frame->WriteSource(bitmap, nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

} // namespace

bool RenderPreview(const std::wstring& dir) {
    Gfx gfx;
    if (!CreateGfx(gfx) || !bruma::core::EnsureDirectory(dir)) return false;

    View base;
    base.version = L"0.2.2";
    base.installedVersion = L"0.2.1";
    base.dir = L"C:\\Users\\You\\AppData\\Local\\Programs\\Bruma";
    base.logPath = L"C:\\Users\\You\\AppData\\Roaming\\Bruma\\bruma.log";
    base.status = Tr(L"Copying files...");
    struct Shot {
        const char* name;
        Flow flow;
        Page page;
        bool chooser;
        int percent;
        bool ok;
    };
    const Shot shots[] = {
        {"1-welcome", Flow::Install, Page::Welcome, false, 0, true},     {"2-options", Flow::Install, Page::Options, false, 0, true},
        {"3-working", Flow::Install, Page::Working, false, 62, true},    {"4-done", Flow::Install, Page::Done, false, 100, true},
        {"5-failed", Flow::Install, Page::Done, false, 40, false},       {"6-home", Flow::Update, Page::Home, true, 0, true},
        {"7-confirm", Flow::Uninstall, Page::Confirm, true, 0, true},
    };
    const float scale = 1.5f;
    const UINT pixelsW = static_cast<UINT>(kWidth * scale);
    const UINT pixelsH = static_cast<UINT>(kHeight * scale);
    bool ok = true;
    for (const bool light : {true, false}) {
        theme::Apply(light);
        for (const Shot& shot : shots) {
            View view = base;
            view.flow = shot.flow;
            view.page = shot.page;
            view.chooser = shot.chooser;
            view.percent = shot.percent;
            view.ok = shot.ok;
            if (!shot.ok) view.error = Tr(L"The download failed.");
            ComPtr<IWICBitmap> bitmap;
            ComPtr<ID2D1RenderTarget> target;
            const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * scale, 96 * scale);
            if (FAILED(gfx.wic->CreateBitmap(pixelsW, pixelsH, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.GetAddressOf())) ||
                FAILED(gfx.d2d->CreateWicBitmapRenderTarget(bitmap.Get(), props, target.GetAddressOf()))) {
                ok = false;
                continue;
            }
            std::vector<Hit> hits;
            Paint(gfx, target.Get(), view, hits, 0, 0);
            const std::string name = std::string(shot.name) + (light ? "-light.png" : "-dark.png");
            ok = SavePng(gfx, bitmap.Get(), pixelsW, pixelsH, dir + L"\\" + std::wstring(name.begin(), name.end())) && ok;
        }
    }
    return ok;
}

// ---------------------------------------------------------------- the window

namespace {

constexpr UINT kWmProgress = WM_APP + 1;
constexpr UINT kWmDone = WM_APP + 2;

struct Wizard {
    HWND window = nullptr;
    Gfx gfx;
    ComPtr<ID2D1HwndRenderTarget> target;
    View view;
    std::vector<Hit> hits;
    int hover = 0;
    int press = 0;
    int focus = 0;
    UINT dpi = 96;
    bool tracking = false;
    bool worked = false;
    Job job;
    std::thread worker;
};
Wizard* gWizard = nullptr;

void Redraw(const Wizard& w) { InvalidateRect(w.window, nullptr, FALSE); }

int HitAt(const Wizard& w, LPARAM lParam) {
    const float x = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / w.dpi;
    const float y = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / w.dpi;
    for (const Hit& h : w.hits) {
        if (x >= h.rect.left && x < h.rect.right && y >= h.rect.top && y < h.rect.bottom) return h.id;
    }
    return 0;
}

void StartWork(Wizard& w) {
    w.view.page = Page::Working;
    w.view.percent = 0;
    w.view.status = Tr(L"Starting...");
    w.worked = true;
    const Flow flow = w.view.flow;
    const Choices choices = w.view.choices;
    Wizard* const self = &w;
    w.worker = std::thread([self, flow, choices] {
        std::wstring error;
        const bool ok = self->job(flow, choices, error);
        PostMessageW(self->window, kWmDone, ok ? 1 : 0, ok ? 0 : reinterpret_cast<LPARAM>(new std::wstring(error)));
    });
}

// Goes to `page` of the flow; arriving at Working starts the job.
void GoTo(Wizard& w, Page page) {
    w.view.page = page;
    w.focus = 0;
    if (page == Page::Working) StartWork(w);
}

void Activate(Wizard& w, int id) {
    View& v = w.view;
    if (id == kBack) {
        Page page = v.page;
        if (core::setup::Back(v.flow, v.chooser, page)) GoTo(w, page);
    } else if (id == kContinue) {
        if (v.page == Page::Done) {
            DestroyWindow(w.window);
        } else if (v.page == Page::Home) {
            v.flow = v.homeSelection == 0 ? Flow::Update : Flow::Uninstall;
            GoTo(w, core::setup::Sequence(v.flow).front());
        } else if (v.page != Page::Working) {
            Page page = v.page;
            if (core::setup::Next(v.flow, page)) GoTo(w, page);
        }
    } else if (id >= kOptionBase && id < kOptionBase + 3) {
        bool* const options[] = {&v.choices.startWithWindows, &v.choices.useExplorer, &v.choices.openWhenDone};
        *options[id - kOptionBase] = !*options[id - kOptionBase];
    } else if (id >= kHomeBase && id < kHomeBase + 2) {
        v.homeSelection = id - kHomeBase;
    }
    Redraw(w);
}

void MoveFocus(Wizard& w, bool forward) {
    if (w.hits.empty()) return;
    const int count = static_cast<int>(w.hits.size());
    int index = -1;
    for (int i = 0; i < count; ++i) {
        if (w.hits[i].id == w.focus) index = i;
    }
    index = index < 0 ? (forward ? 0 : count - 1) : (index + (forward ? 1 : count - 1)) % count;
    w.focus = w.hits[index].id;
    Redraw(w);
}

void ApplyTheme(Wizard& w) {
    const bool light = SystemIsLight();
    theme::Apply(light);
    const BOOL dark = light ? FALSE : TRUE;
    DwmSetWindowAttribute(w.window, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    Redraw(w);
}

LRESULT CALLBACK WizardProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    Wizard* const w = gWizard;
    if (!w || !w->window) return DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(window, &ps);
        if (w->target) Paint(w->gfx, w->target.Get(), w->view, w->hits, w->hover, w->focus);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (w->target) w->target->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
        return 0;
    case WM_DPICHANGED: {
        w->dpi = HIWORD(wParam);
        if (w->target) w->target->SetDpi(static_cast<float>(w->dpi), static_cast<float>(w->dpi));
        const RECT* const next = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(window, nullptr, next->left, next->top, next->right - next->left, next->bottom - next->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_SETTINGCHANGE:
        ApplyTheme(*w);
        return 0;
    case WM_MOUSEMOVE: {
        if (!w->tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
            w->tracking = true;
        }
        const int id = HitAt(*w, lParam);
        if (id != w->hover) {
            w->hover = id;
            Redraw(*w);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        w->tracking = false;
        w->hover = 0;
        Redraw(*w);
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT && w->hover != 0) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN:
        w->press = HitAt(*w, lParam);
        w->focus = 0;
        SetCapture(window);
        return 0;
    case WM_LBUTTONUP: {
        ReleaseCapture();
        const int id = HitAt(*w, lParam);
        if (id != 0 && id == w->press) Activate(*w, id);
        w->press = 0;
        return 0;
    }
    case WM_KEYDOWN: {
        const Page page = w->view.page;
        if (wParam == VK_TAB) {
            MoveFocus(*w, GetKeyState(VK_SHIFT) >= 0);
        } else if (wParam == VK_RETURN) {
            Activate(*w, w->focus == kBack ? kBack : kContinue);
        } else if (wParam == VK_SPACE && w->focus != 0) {
            Activate(*w, w->focus);
        } else if (wParam == VK_ESCAPE) {
            Page back = page;
            if (core::setup::Back(w->view.flow, w->view.chooser, back)) Activate(*w, kBack);
            else if (page != Page::Working) SendMessageW(window, WM_CLOSE, 0, 0);
        } else if (page == Page::Home && (wParam == VK_UP || wParam == VK_DOWN)) {
            Activate(*w, kHomeBase + (wParam == VK_UP ? 0 : 1));
        }
        return 0;
    }
    case kWmProgress: {
        std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lParam));
        w->view.status = *text;
        w->view.percent = static_cast<int>(wParam);
        Redraw(*w);
        return 0;
    }
    case kWmDone: {
        std::unique_ptr<std::wstring> error(reinterpret_cast<std::wstring*>(lParam));
        w->view.ok = wParam != 0;
        if (error) w->view.error = *error;
        w->view.page = Page::Done;
        w->hover = 0;
        w->focus = 0;
        Redraw(*w);
        return 0;
    }
    case WM_CLOSE:
        if (w->view.page != Page::Working) DestroyWindow(window); // not while the files are being replaced
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

} // namespace

void PostProgress(const std::wstring& text, int percent) {
    if (!gWizard || !gWizard->window) return;
    PostMessageW(gWizard->window, kWmProgress, static_cast<WPARAM>(percent), reinterpret_cast<LPARAM>(new std::wstring(text)));
}

int RunWizard(HINSTANCE instance, const RunInfo& info, Job job) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Wizard wizard;
    wizard.job = std::move(job);
    if (!CreateGfx(wizard.gfx)) return 1;
    wizard.view.flow = info.start.flow;
    wizard.view.page = info.start.page;
    wizard.view.chooser = info.start.chooser;
    wizard.view.version = info.version;
    wizard.view.installedVersion = info.installedVersion;
    wizard.view.dir = info.dir;
    wizard.view.logPath = info.logPath;

    WNDCLASSEXW windowClass{sizeof(windowClass)};
    windowClass.lpfnWndProc = WizardProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    windowClass.hIconSm = windowClass.hIcon;
    windowClass.lpszClassName = L"BrumaSetup";
    RegisterClassExW(&windowClass);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    wizard.dpi = GetDpiForSystem();
    RECT frame{0, 0, static_cast<LONG>(std::lround(kWidth * wizard.dpi / 96.0f)), static_cast<LONG>(std::lround(kHeight * wizard.dpi / 96.0f))};
    AdjustWindowRectExForDpi(&frame, style, FALSE, 0, wizard.dpi);
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    const int width = frame.right - frame.left;
    const int height = frame.bottom - frame.top;
    gWizard = &wizard;
    const std::wstring title = Tr(L"Bruma Setup");
    wizard.window = CreateWindowExW(0, windowClass.lpszClassName, title.c_str(), style, area.left + (area.right - area.left - width) / 2,
                                    area.top + (area.bottom - area.top - height) / 2, width, height, nullptr, nullptr, instance, nullptr);
    if (!wizard.window) {
        gWizard = nullptr;
        return 1;
    }
    RECT client{};
    GetClientRect(wizard.window, &client);
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties();
    props.dpiX = props.dpiY = static_cast<float>(wizard.dpi);
    wizard.gfx.d2d->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(wizard.window, D2D1::SizeU(client.right, client.bottom)),
                                           wizard.target.GetAddressOf());
    ApplyTheme(wizard);
    ShowWindow(wizard.window, SW_SHOW);
    if (info.start.page == Page::Working) StartWork(wizard); // "--update" has nothing to ask: it goes straight to work

    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (wizard.worker.joinable()) wizard.worker.join();
    gWizard = nullptr;
    return wizard.worked ? (wizard.view.ok ? 0 : 1) : 3;
}

} // namespace bruma::setup

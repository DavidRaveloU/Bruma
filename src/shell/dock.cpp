#include "shell/dock.h"

#include "shell/dock_preview.h"
#include "shell/popup_menu.h"

#include <d2d1_3.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/dock_model.h"
#include "core/i18n.h"
#include "core/log.h"
#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/app_icon.h"
#include "platform/app_index.h"
#include "platform/app_names.h"
#include "platform/appbar.h"
#include "platform/display.h"
#include "platform/focus.h"
#include "platform/open_windows.h"
#include "platform/recycle_bin.h"
#include "platform/settings_store.h"
#include "platform/window_actions.h"
#include "platform/windows_taskbar.h"
#include "platform/work_area.h"
#include "ui/dock_layout.h"
#include "ui/glass.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using core::i18n::Tr;

namespace {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

constexpr wchar_t kClassName[] = L"BrumaDock";
constexpr UINT_PTR kPollTimer = 1;
constexpr UINT_PTR kAnimTimer = 2;
constexpr UINT_PTR kPreviewTimer = 3;
constexpr UINT_PTR kSettleTimer = 4; // one more paint after the window changed size
constexpr UINT kSettleMs = 50;
constexpr UINT kPreviewPollMs = 60;
constexpr long long kPreviewDelayMs = 350; // how long the pointer rests on an icon before its card opens
constexpr float kPreviewGapDip = 30.0f;    // between the pill and the card, clear of the lifted icon
constexpr UINT kAnimMs = 8;
constexpr float kAnimRate = 24.0f; // how fast the magnification follows the pointer, per second
constexpr UINT kPollMs = 500;
constexpr UINT kIconsReady = WM_APP + 1;
constexpr int kIconRequestPx = 96;
constexpr float kDotRadiusDip = 2.5f;
constexpr char kPinsKey[] = "dock.pinned";

enum MenuCommand : UINT { kOpen = 1, kPin, kClose, kEmptyBin, kLockDrag };

constexpr float kDragStartDip = 6.0f; // how far the pointer must move before a press becomes a drag

// The icons the worker threads have fetched, shared with the window so that a thread that
// finishes after the Dock closed has somewhere safe to write.
struct IconBank {
    std::mutex mutex;
    std::map<std::wstring, std::shared_ptr<const platform::AppIconPixels>> icons; // null: the shell has none
    std::vector<std::wstring> asked;
    std::atomic<HWND> window{nullptr};
};

std::wstring Key(const std::wstring& entry) {
    std::wstring key = entry;
    for (wchar_t& c : key) c = static_cast<wchar_t>(towlower(c));
    return key;
}

// The icon of an item: the Recycle Bin has one for empty and one for full.
std::wstring IconKey(const core::DockItem& item) { return Key(item.entry) + (item.trashFull ? L"|full" : L""); }

bool IsAppsFolderEntry(const std::wstring& entry) { return entry.rfind(L"shell:AppsFolder\\", 0) == 0; }

// The colour an icon is known by: its pixels averaged, the saturated ones counting most. A grey or white
// icon has none; false then. `top` and `bottom` are the tile's gradient: the same hue, bright then deep.
bool TileColors(const platform::AppIconPixels& icon, D2D1_COLOR_F& top, D2D1_COLOR_F& bottom) {
    const int n = icon.size;
    if (n < 8 || icon.bgra.size() < static_cast<size_t>(n) * n * 4) return false;
    double sum[3] = {0, 0, 0}, weight = 0;
    for (size_t i = 0; i + 3 < static_cast<size_t>(n) * n * 4; i += 4) {
        const double a = icon.bgra[i + 3] / 255.0;
        if (a < 0.5) continue;
        const double b = icon.bgra[i] / 255.0 / a, g = icon.bgra[i + 1] / 255.0 / a, r = icon.bgra[i + 2] / 255.0 / a;
        const double hi = (std::max)({r, g, b}), lo = (std::min)({r, g, b});
        const double saturation = hi > 0 ? (hi - lo) / hi : 0;
        const double w = saturation * saturation * a;
        sum[0] += r * w;
        sum[1] += g * w;
        sum[2] += b * w;
        weight += w;
    }
    if (weight < n * n * 0.01) return false;
    const double r = sum[0] / weight, g = sum[1] / weight, b = sum[2] / weight;
    const double hi = (std::max)({r, g, b}), lo = (std::min)({r, g, b});
    if (hi <= 0 || (hi - lo) / hi < 0.15) return false;
    double h;
    if (hi == r) h = std::fmod((g - b) / (hi - lo), 6.0);
    else if (hi == g) h = (b - r) / (hi - lo) + 2.0;
    else h = (r - g) / (hi - lo) + 4.0;
    if (h < 0) h += 6.0;
    const auto hsv = [&](double saturation, double value) {
        const double c = value * saturation, x = c * (1 - std::fabs(std::fmod(h, 2.0) - 1)), m = value - c;
        const double rgb[6][3] = {{c, x, 0}, {x, c, 0}, {0, c, x}, {0, x, c}, {x, 0, c}, {c, 0, x}};
        const double* k = rgb[static_cast<int>(h) % 6];
        return D2D1::ColorF(static_cast<float>(k[0] + m), static_cast<float>(k[1] + m), static_cast<float>(k[2] + m));
    };
    const double saturation = (std::min)(0.85, (hi - lo) / hi + 0.1);
    top = hsv(saturation, 0.78);
    bottom = hsv((std::min)(0.95, saturation + 0.1), 0.45);
    return true;
}

ComPtr<ID2D1LinearGradientBrush> MakePlate(ID2D1DeviceContext* context, const D2D1_COLOR_F& top, const D2D1_COLOR_F& bottom) {
    const D2D1_GRADIENT_STOP stops[2] = {{0.0f, top}, {1.0f, bottom}};
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> brush;
    if (SUCCEEDED(context->CreateGradientStopCollection(stops, 2, collection.GetAddressOf()))) {
        context->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, 1)),
                                           collection.Get(), brush.GetAddressOf());
    }
    return brush;
}

constexpr float kIconCornerRatio = 0.225f; // corner radius of the icon square, as macOS draws it
constexpr float kIconGlyphInset = 0.12f;   // a bare glyph's margin inside its plate, per side

// Where the icon's own square is, when it has one: the box of its opaque pixels is square and its four
// edges are solid there (the corners of a rounded one are clear, so only the middles are checked). Many
// apps ship a square with a transparent margin around it. A bare glyph (Notepad, a folder) has none.
bool FindOwnSquare(const platform::AppIconPixels& icon, D2D1_RECT_F& square) {
    const int n = icon.size;
    if (n < 8 || icon.bgra.size() < static_cast<size_t>(n) * n * 4) return false;
    const auto alpha = [&](int x, int y) { return icon.bgra[(static_cast<size_t>(y) * n + x) * 4 + 3]; };
    int x0 = n, y0 = n, x1 = -1, y1 = -1;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            if (alpha(x, y) < 200) continue;
            x0 = (std::min)(x0, x);
            y0 = (std::min)(y0, y);
            x1 = (std::max)(x1, x);
            y1 = (std::max)(y1, y);
        }
    }
    const int w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (x1 < 0 || w < n / 2 || std::abs(w - h) * 12 > w) return false;
    const int edge = (std::max)(2, n / 48); // a soft edge is not solid; look a little inside it
    int solid = 0, total = 0;
    for (int i = w / 5; i < w - w / 5; ++i) {
        solid += (alpha(x0 + i, y0 + edge) >= 240) + (alpha(x0 + i, y1 - edge) >= 240);
        total += 2;
    }
    for (int i = h / 5; i < h - h / 5; ++i) {
        solid += (alpha(x0 + edge, y0 + i) >= 240) + (alpha(x1 - edge, y0 + i) >= 240);
        total += 2;
    }
    if (solid * 10 < total * 9) return false;
    square = D2D1::RectF(static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1 + 1), static_cast<float>(y1 + 1));
    return true;
}

} // namespace

struct Dock::Impl {
    HINSTANCE instance = nullptr;
    gfx::Device* device = nullptr;
    platform::SettingsStore* settings = nullptr;
    platform::WindowsTaskbar* taskbar = nullptr;
    HWND hwnd = nullptr;
    gfx::Surface surface;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> initial;
    ComPtr<IDWriteTextFormat> labelFormat;

    std::vector<std::wstring> pins;
    std::vector<std::wstring> openOrder;
    std::function<void(const std::wstring&)> openFolder;
    bool trashFull = false;                              // the bin holds something, as of trashChecked
    std::chrono::steady_clock::time_point trashChecked{};
    bool TrashFull();
    bool HasTrash() const { return !items.empty() && items.back().trash; }
    std::vector<core::DockItem> items;
    ui::DockLayout layout;
    std::shared_ptr<IconBank> bank = std::make_shared<IconBank>();
    int hover = -1;
    std::vector<float> scales, targets; // the size of each icon now and where it is heading
    bool animating = false;
    DockPreview preview;
    PopupMenu menu;
    bool previewTimerOn = false;
    std::wstring previewEntry; // the app whose card is open
    int shownHover = -1; // the icon `hoverSince` counts for
    std::chrono::steady_clock::time_point hoverSince;
    bool expanded = false;      // the window is the big one, while the pointer is on the Dock
    bool pointerActive = false; // the pointer is over the pill or an icon
    std::chrono::steady_clock::time_point lastTick;
    std::map<std::wstring, ComPtr<ID2D1Bitmap>> bitmaps;
    std::map<std::wstring, ComPtr<ID2D1LinearGradientBrush>> plateBrushes; // built on first draw
    std::map<std::wstring, std::pair<D2D1_COLOR_F, D2D1_COLOR_F>> tileColors; // per icon key: the plate gradient of a bare glyph
    std::map<std::wstring, D2D1_RECT_F> ownSquare; // per icon key, in bitmap pixels: icons that are a square tile
    bool tracking = false;
    // Dragging a pinned icon to a new place: `pressed` is the item under the button, `dragging` once the
    // pointer moved far enough; the items are reordered live and `dragX` is where the icon follows the pointer.
    int pressed = -1;
    float pressX = 0.0f;
    bool dragging = false;
    float dragX = 0.0f;
    int PinnedCount() const {
        return static_cast<int>(std::count_if(items.begin(), items.end(), [](const core::DockItem& i) { return i.pinned; }));
    }
    void BeginPress(int index, float layoutX);
    void MoveDrag(float layoutX);
    void EndPress(bool commit);
    bool hiddenForFullscreen = false;
    bool running = false;

    float Dpi() const {
        const UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 0;
        return dpi ? static_cast<float>(dpi) : 96.0f;
    }
    int Px(float dip) const { return static_cast<int>(std::lround(dip * Dpi() / 96.0f)); }

    bool Create();
    void Refresh();
    void Relayout();
    void Place();
    void Paint();
    void RequestIcons();
    void OnClick(int index);
    void OnContextMenu(int index, POINT screen);
    void SavePins();
    ui::DockFrame Frame() const { return ui::ArrangeFrame(layout, scales); }
    // Where the pill's top-left corner is in the window: the big window has room for the icons that
    // grow and their name; the idle one holds just the pill and its shadow.
    // The window is always the big one, so nothing on screen moves when the pointer comes or goes;
    // `expanded` only decides how much of it takes the mouse (see ApplyRegion).
    float OriginX() const { return ui::kDockSpreadDip; }
    float OriginY() const { return ui::kDockRiseDip; }
    void ApplyRegion();
    void SetExpanded(bool value);
    void ShowPreview(int index);
    void StopPreviewTimer();
    int ItemAtPoint(D2D1_POINT_2F windowDip) const;
    bool InHitZone(D2D1_POINT_2F windowDip) const;
    void SetPointer(float layoutX, float layoutY);
    void ClearPointer();
    void Animate();
    void StartAnimation();
    void UpdateFullscreen();
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
};

bool Dock::Impl::Create() {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite.GetAddressOf())))) {
        return false;
    }
    if (FAILED(dwrite->CreateTextFormat(th::UiFont, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, 22.0f, L"en-us", initial.GetAddressOf())) ||
        FAILED(initial->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER)) ||
        FAILED(initial->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER))) {
        return false;
    }
    if (FAILED(dwrite->CreateTextFormat(th::UiFont, nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                        DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"en-us", labelFormat.GetAddressOf())) ||
        FAILED(labelFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP))) {
        return false;
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    // Never takes the focus: a click on the Dock must not steal it from the app being used.
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP, kClassName,
                           L"BrumaDock", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd != nullptr;
}

// What is open now, laid out; repainted only when something the user would see changed.
void Dock::Impl::Refresh() {
    if (dragging) return; // the order on screen is the user's, until the icon is dropped
    std::vector<core::DockItem> next = core::BuildDockItems(pins, platform::ListOpenWindows(), openOrder);
    for (core::DockItem& item : next) {
        const std::wstring name = platform::AppNameFor(item.entry);
        if (!name.empty()) item.label = name;
    }
    // "Only pinned apps": the others are left out, running or not.
    if (!settings->Bool("dock.running_apps")) {
        next.erase(std::remove_if(next.begin(), next.end(), [](const core::DockItem& i) { return !i.pinned; }), next.end());
    }
    if (settings->Bool("dock.trash")) {
        core::DockItem bin;
        bin.entry = core::kDockTrashEntry;
        bin.label = Tr(L"Recycle Bin");
        bin.trash = true;
        bin.trashFull = TrashFull();
        next.push_back(std::move(bin));
    }
    const auto same = [](const core::DockItem& a, const core::DockItem& b) {
        return a.entry == b.entry && a.label == b.label && a.pinned == b.pinned && a.active == b.active && a.windows == b.windows &&
               a.trash == b.trash && a.trashFull == b.trashFull;
    };
    if (next.size() == items.size() && std::equal(next.begin(), next.end(), items.begin(), same)) return;
    const std::wstring open = preview.Visible() ? previewEntry : std::wstring();
    items = std::move(next);
    Relayout();
    // An open card follows its app: a window that opened or closed updates it, and an app that has
    // no window left takes it away.
    if (!open.empty()) {
        const auto found = std::find_if(items.begin(), items.end(), [&](const core::DockItem& i) { return core::SameEntry(i.entry, open); });
        if (found != items.end() && found->running()) ShowPreview(static_cast<int>(found - items.begin()));
        else preview.Hide();
    }
}

// Asking the shell costs a little, and the bin changes rarely: once every couple of seconds is plenty.
bool Dock::Impl::TrashFull() {
    const auto now = std::chrono::steady_clock::now();
    if (now - trashChecked >= std::chrono::seconds(2)) {
        SHQUERYRBINFO info{sizeof(info)};
        trashFull = SUCCEEDED(SHQueryRecycleBinW(nullptr, &info)) && info.i64NumItems > 0;
        trashChecked = now;
    }
    return trashFull;
}

void Dock::Impl::Relayout() {
    const RECT monitor = platform::MonitorRect(hwnd);
    const float scale = Dpi() / 96.0f;
    const float available = static_cast<float>(monitor.right - monitor.left) / scale - 2.0f * ui::kDockSpreadDip;
    const int pinned = static_cast<int>(std::count_if(items.begin(), items.end(), [](const core::DockItem& i) { return i.pinned; }));
    layout = ui::ComputeDockLayout(static_cast<int>(items.size()), pinned, available,
                                   static_cast<float>(settings->Int("dock.size")), HasTrash(), settings->Bool("dock.separator"));
    hover = -1;
    scales.assign(items.size(), 1.0f);
    targets = scales;
    if (animating) {
        KillTimer(hwnd, kAnimTimer);
        animating = false;
    }
    pointerActive = false;
    expanded = false;
    RequestIcons();
    Place();
    Paint();
}

// Centred at the bottom of the primary monitor, and the work area ends above it.
void Dock::Impl::Place() {
    if (!hwnd) return;
    if (layout.icon.empty()) {
        ShowWindow(hwnd, SW_HIDE);
        platform::ReleaseBottomOfPrimary();
        return;
    }
    const RECT monitor = platform::MonitorRect(hwnd);
    // Its bottom is the screen's, so the pill sits kDockMarginDip above it and stays put when the
    // window grows or shrinks. A clear window must not cover other apps for long: HTTRANSPARENT only
    // passes clicks to windows of the same thread, so the big one exists only while it is in use.
    const int width = Px(layout.widthDip + 2.0f * OriginX());
    const int height = Px(OriginY() + layout.heightDip + ui::kDockMarginDip);
    const int left = monitor.left + ((monitor.right - monitor.left) - width) / 2;
    const int top = monitor.bottom - height;
    SetWindowPos(hwnd, HWND_TOPMOST, left, top, width, height,
                 SWP_NOACTIVATE | (hiddenForFullscreen ? SWP_HIDEWINDOW : SWP_SHOWWINDOW) |
                     // Raised again only when it first appears: raising it every time it resizes put it above
                     // a menu or a card that opened after it.
                     (IsWindowVisible(hwnd) ? SWP_NOZORDER : 0));
    ApplyRegion();
    platform::ReserveBottomOfPrimary(Px(ui::DockReservedDip(layout)));
    // The window just changed size and the caller paints once. Without the magnification there are no
    // animation frames after that, so a paint that failed or came before the system finished resizing
    // would leave the old picture on screen (a second dock): paint once more shortly after.
    SetTimer(hwnd, kSettleTimer, kSettleMs, nullptr);
}

// A fullscreen app (a game, a video) has the whole screen; the Dock steps aside like the bar.
void Dock::Impl::UpdateFullscreen() {
    const bool fullscreen = platform::ForegroundIsFullscreen(hwnd);
    if (fullscreen == hiddenForFullscreen) return;
    hiddenForFullscreen = fullscreen;
    if (fullscreen) preview.Hide();
    if (layout.icon.empty()) return;
    if (fullscreen) {
        ShowWindow(hwnd, SW_HIDE);
    } else {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

// Icons come from the shell, which is slow for a Store app; they are fetched on a thread and the
// window repaints when they arrive. An entry is asked for once.
void Dock::Impl::RequestIcons() {
    std::vector<std::pair<std::wstring, std::wstring>> wanted; // icon key, entry
    {
        std::lock_guard<std::mutex> lock(bank->mutex);
        for (const core::DockItem& item : items) {
            const std::wstring key = IconKey(item);
            if (std::find(bank->asked.begin(), bank->asked.end(), key) != bank->asked.end()) continue;
            bank->asked.push_back(key);
            wanted.emplace_back(key, item.entry);
        }
    }
    if (wanted.empty()) return;
    bank->window = hwnd;
    std::thread([bank = bank, wanted = std::move(wanted)] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        for (const auto& [key, entry] : wanted) {
            std::shared_ptr<const platform::AppIconPixels> icon = platform::AppIconForItem(entry, kIconRequestPx);
            {
                std::lock_guard<std::mutex> lock(bank->mutex);
                bank->icons[key] = std::move(icon);
            }
            if (HWND window = bank->window.load()) PostMessageW(window, kIconsReady, 0, 0);
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }).detach();
}

void Dock::Impl::Paint() {
    if (!device || !hwnd || layout.icon.empty()) return;
    RECT client{};
    GetClientRect(hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    if (!surface.Valid()) {
        if (!surface.Attach(*device, hwnd, client.right, client.bottom, Dpi())) return;
    } else if (!surface.Resize(*device, client.right, client.bottom)) {
        SetTimer(hwnd, kSettleTimer, kSettleMs, nullptr); // try again rather than leave the old frame
        return;
    }

    surface.Draw(*device, [&](ID2D1DeviceContext* context, float width, float) {
        const ui::DockFrame frame = Frame();
        const float ox = OriginX(), oy = OriginY();
        const float left = ox + frame.left, right = ox + frame.right, top = oy, bottom = oy + layout.heightDip;
        const float radius = ui::kDockRadiusDip;

        const bool uniform = settings->Bool("dock.uniform_icons");
        ComPtr<ID2D1SolidColorBrush> text, dim, accent, tile;
        ComPtr<ID2D1LinearGradientBrush> plate;
        context->CreateSolidColorBrush(bruma::ui::theme::Overlay(0.96f), text.GetAddressOf());
        context->CreateSolidColorBrush(bruma::ui::theme::Overlay(0.55f), dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::GroupBg, tile.GetAddressOf());
        plate = MakePlate(context, D2D1::ColorF(0x4A5060), D2D1::ColorF(0x2B2F3A)); // grey and white glyphs: slate

        const auto glass = [&](const D2D1_RECT_F& rect, float cornerRadius) { ui::DrawGlass(context, rect, cornerRadius); };
        const auto shadow = [&](const D2D1_RECT_F& rect, float cornerRadius, float strength, float drop) {
            ui::DrawGlassShadow(context, rect, cornerRadius, strength, drop);
        };

        shadow(D2D1::RectF(left, top, right, bottom), radius, 0.032f, 7.0f);
        glass(D2D1::RectF(left, top, right, bottom), radius);

        for (const float lineX : {frame.separatorX, frame.trashSeparatorX}) {
            if (lineX < 0.0f) continue;
            dim->SetOpacity(0.18f);
            context->DrawLine(D2D1::Point2F(ox + lineX, top + 14.0f), D2D1::Point2F(ox + lineX, bottom - 18.0f), dim.Get(), 1.0f);
            dim->SetOpacity(0.55f);
        }

        // The hovered icon last, so a growing one is never covered by its neighbour.
        std::vector<size_t> order;
        for (size_t i = 0; i < items.size() && i < frame.icon.size(); ++i) {
            if (static_cast<int>(i) != hover && !(dragging && static_cast<int>(i) == pressed)) order.push_back(i);
        }
        if (hover >= 0 && hover < static_cast<int>(frame.icon.size())) order.push_back(static_cast<size_t>(hover));
        if (dragging && pressed >= 0 && pressed < static_cast<int>(frame.icon.size())) order.push_back(static_cast<size_t>(pressed));

        for (const size_t i : order) {
            const core::DockItem& item = items[i];
            D2D1_RECT_F rect = D2D1::RectF(ox + frame.icon[i].left, oy + frame.icon[i].top,
                                           ox + frame.icon[i].right, oy + frame.icon[i].bottom);
            if (dragging && static_cast<int>(i) == pressed) {
                // The icon being moved follows the pointer, a little raised.
                const float half = (rect.right - rect.left) / 2.0f;
                const float centre = std::clamp(ox + dragX, ox + frame.left + half, ox + frame.right - half);
                rect = D2D1::RectF(centre - half, rect.top - 8.0f, centre + half, rect.bottom - 8.0f);
            }

            const std::wstring key = IconKey(item);
            ComPtr<ID2D1Bitmap> bitmap;
            bool known = false;
            {
                std::lock_guard<std::mutex> lock(bank->mutex);
                const auto found = bank->icons.find(key);
                if (found != bank->icons.end()) {
                    known = true;
                    const auto cached = bitmaps.find(key);
                    if (cached != bitmaps.end()) {
                        bitmap = cached->second;
                    } else if (const auto& pixels = found->second; pixels && pixels->size > 0) {
                        context->CreateBitmap(
                            D2D1::SizeU(pixels->size, pixels->size), pixels->bgra.data(), pixels->size * 4,
                            D2D1::BitmapProperties(
                                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                            bitmap.GetAddressOf());
                        if (bitmap) {
                            bitmaps[key] = bitmap;
                            D2D1_RECT_F square;
                            if (FindOwnSquare(*pixels, square)) {
                                ownSquare[key] = square;
                            } else if (D2D1_COLOR_F bright, deep; TileColors(*pixels, bright, deep)) {
                                tileColors[key] = {bright, deep};
                            }
                        }
                    }
                }
            }
            if (bitmap && !uniform) {
                context->DrawBitmap(bitmap.Get(), rect, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
            } else if (bitmap) {
                // One shape for every app, as macOS does: an icon that already fills its square is cut to the
                // rounded square; a bare glyph (Notepad, a folder) sits on a plate of that shape.
                const float side = rect.right - rect.left;
                const D2D1_ROUNDED_RECT shape = D2D1::RoundedRect(rect, side * kIconCornerRatio, side * kIconCornerRatio);
                const auto own = ownSquare.find(key);
                if (own != ownSquare.end()) {
                    // Crop to the icon's own square and cut it to the common shape.
                    ComPtr<ID2D1BitmapBrush> fill;
                    const D2D1_RECT_F src = own->second;
                    const float k = bitmap->GetSize().width / static_cast<float>(bitmap->GetPixelSize().width); // pixels to DIPs
                    const float scale = side / ((src.right - src.left) * k);
                    if (SUCCEEDED(context->CreateBitmapBrush(bitmap.Get(), fill.GetAddressOf()))) {
                        fill->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                        fill->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                                           D2D1::Matrix3x2F::Translation(rect.left - src.left * k * scale, rect.top - src.top * k * scale));
                        context->FillRoundedRectangle(shape, fill.Get());
                    }
                } else {
                    ComPtr<ID2D1LinearGradientBrush> fill = plate;
                    if (const auto colours = tileColors.find(key); colours != tileColors.end()) {
                        auto& cached = plateBrushes[key];
                        if (!cached) cached = MakePlate(context, colours->second.first, colours->second.second);
                        if (cached) fill = cached;
                    }
                    if (fill) {
                        fill->SetStartPoint(D2D1::Point2F(rect.left, rect.top));
                        fill->SetEndPoint(D2D1::Point2F(rect.left, rect.bottom));
                        context->FillRoundedRectangle(shape, fill.Get());
                    }
                    const float inset = side * kIconGlyphInset;
                    context->DrawBitmap(bitmap.Get(), D2D1::RectF(rect.left + inset, rect.top + inset, rect.right - inset, rect.bottom - inset),
                                        1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
                }
            } else {
                // Not here yet, or the shell has no icon: a tile with the first letter.
                ui::FillPill(context, tile.Get(), ui::RoundedRect(rect, (rect.right - rect.left) * 0.22f));
                if (known && !item.label.empty()) {
                    const wchar_t letter[2] = {static_cast<wchar_t>(towupper(item.label[0])), L'\0'};
                    context->DrawText(letter, 1, initial.Get(), rect, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }

            if (item.running()) {
                const D2D1_POINT_2F dot = D2D1::Point2F((rect.left + rect.right) / 2.0f,
                                                        oy + layout.icon[i].bottom + ui::kDockDotRowDip / 2.0f + 1.0f);
                if (item.active) {
                    accent->SetOpacity(0.28f);
                    context->FillEllipse(D2D1::Ellipse(dot, 5.5f, 5.5f), accent.Get());
                    accent->SetOpacity(1.0f);
                    context->FillEllipse(D2D1::Ellipse(dot, 2.6f, 2.6f), accent.Get());
                } else {
                    context->FillEllipse(D2D1::Ellipse(dot, 2.3f, 2.3f), dim.Get());
                }
            }
        }

        // The name of the icon under the pointer, in a little glass plate above it.
        if (!preview.Visible() && !menu.Visible() && hover >= 0 && hover < static_cast<int>(items.size()) && !items[static_cast<size_t>(hover)].label.empty()) {
            const std::wstring& name = items[static_cast<size_t>(hover)].label;
            ComPtr<IDWriteTextLayout> measured;
            if (SUCCEEDED(dwrite->CreateTextLayout(name.c_str(), static_cast<UINT32>(name.size()), labelFormat.Get(),
                                                   400.0f, 20.0f, measured.GetAddressOf()))) {
                DWRITE_TEXT_METRICS metrics{};
                measured->GetMetrics(&metrics);
                const D2D1_RECT_F icon = frame.icon[static_cast<size_t>(hover)];
                const float boxW = metrics.width + 24.0f, boxH = 28.0f;
                const float centre = ox + (icon.left + icon.right) / 2.0f;
                const float boxL = std::clamp(centre - boxW / 2.0f, 6.0f, std::max(6.0f, width - 6.0f - boxW));
                const float boxT = oy + icon.top - 12.0f - boxH;
                const D2D1_RECT_F box = D2D1::RectF(boxL, boxT, boxL + boxW, boxT + boxH);
                shadow(box, boxH / 2.0f, 0.02f, 4.0f);
                glass(box, boxH / 2.0f);
                context->DrawTextLayout(D2D1::Point2F(box.left + 12.0f, box.top + (boxH - metrics.height) / 2.0f),
                                        measured.Get(), text.Get());
            }
        }
    });
}

void Dock::Impl::SavePins() {
    settings->Set(kPinsKey, core::FormatDockPins(pins));
}

int Dock::Impl::ItemAtPoint(D2D1_POINT_2F p) const {
    if (layout.icon.empty()) return -1;
    return Frame().ItemAt(p.x - OriginX(), p.y - OriginY(), layout.icon[0].bottom);
}

// Only the pill and the icons take the mouse; the rest of the window is clear glass, and clicks
// there belong to whatever is underneath.
bool Dock::Impl::InHitZone(D2D1_POINT_2F p) const {
    if (layout.icon.empty()) return false;
    const ui::DockFrame frame = Frame();
    const float x = p.x - OriginX(), y = p.y - OriginY();
    if (x >= frame.left && x <= frame.right && y >= 0.0f && y <= layout.heightDip) return true;
    return ItemAtPoint(p) >= 0;
}

void Dock::Impl::StartAnimation() {
    if (animating) return;
    animating = true;
    lastTick = std::chrono::steady_clock::now();
    SetTimer(hwnd, kAnimTimer, kAnimMs, nullptr);
}

// What of the big window takes the mouse: the pill and its shadow while the pointer is away, all of it
// while it is on the Dock (the lifted icons and their names need the room). The rest is not part of the
// window, so clicks go to whatever is underneath. Only this changes when the pointer comes or goes: the
// window and the picture stay put, so there is no frame in which the two disagree.
void Dock::Impl::ApplyRegion() {
    if (!hwnd) return;
    RECT client{};
    GetClientRect(hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    RECT area = client;
    if (!expanded) {
        area.left = Px(ui::kDockSpreadDip - ui::kDockIdleSideDip);
        area.top = Px(ui::kDockRiseDip - ui::kDockIdleTopDip);
        area.right = client.right - area.left;
    }
    SetWindowRgn(hwnd, CreateRectRgn(area.left, area.top, area.right, area.bottom), FALSE); // the system owns it now
}

void Dock::Impl::SetExpanded(bool value) {
    if (expanded == value) return;
    expanded = value;
    ApplyRegion();
}

void Dock::Impl::SetPointer(float x, float y) {
    pointerActive = true;
    targets = settings->Bool("dock.magnify")
                  ? ui::MagnifyScales(layout, x, static_cast<float>(settings->Int("dock.magnify_amount")) / 100.0f)
                  : std::vector<float>(layout.icon.size(), 1.0f);
    hover = layout.icon.empty() ? -1 : Frame().ItemAt(x, y, layout.icon[0].bottom);
    if (hover != shownHover) {
        shownHover = hover;
        hoverSince = std::chrono::steady_clock::now();
        if (preview.Visible()) {
            // Moving along the icons swaps the card at once; an icon with nothing to show closes it.
            if (hover >= 0 && items[static_cast<size_t>(hover)].running()) ShowPreview(hover);
            else preview.Hide();
        }
    }
    if (!previewTimerOn && !preview.Visible()) {
        previewTimerOn = true;
        SetTimer(hwnd, kPreviewTimer, kPreviewPollMs, nullptr);
    }
    StartAnimation();
}

void Dock::Impl::StopPreviewTimer() {
    if (!previewTimerOn) return;
    previewTimerOn = false;
    KillTimer(hwnd, kPreviewTimer);
}

// The card goes above the icon, clear of the lifted icon and its name, so the pointer can cross
// the gap into it (DockPreview keeps it open meanwhile).
void Dock::Impl::ShowPreview(int index) {
    if (index < 0 || index >= static_cast<int>(items.size()) || layout.icon.empty()) return;
    const core::DockItem& item = items[static_cast<size_t>(index)];
    if (!item.running() || menu.Visible() || !settings->Bool("dock.previews")) return;
    RECT window{};
    GetWindowRect(hwnd, &window);
    const ui::DockFrame plain = ui::ArrangeFrame(layout, std::vector<float>(layout.icon.size(), 1.0f));
    const D2D1_RECT_F icon = plain.icon[static_cast<size_t>(index)];
    PreviewRequest request;
    previewEntry = item.entry;
    request.entry = item.entry;
    request.windows = item.windows;
    request.anchorX = window.left + Px(OriginX() + (icon.left + icon.right) / 2.0f);
    request.dockTopY = window.top + Px(OriginY());
    request.bottomY = request.dockTopY - Px(kPreviewGapDip);
    request.monitor = platform::MonitorRect(hwnd);
    preview.Show(request);
    StopPreviewTimer();
}

void Dock::Impl::ClearPointer() {
    pointerActive = false;
    shownHover = -1;
    StopPreviewTimer();
    targets.assign(items.size(), 1.0f);
    hover = -1;
    StartAnimation();
}

// One step of the magnification: every icon eases toward its target, and the timer stops when
// they all arrived, so an idle Dock costs nothing.
void Dock::Impl::Animate() {
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::clamp(std::chrono::duration<float>(now - lastTick).count(), 0.001f, 0.05f);
    lastTick = now;
    const float k = 1.0f - std::exp(-dt * kAnimRate);
    bool moving = false;
    for (size_t i = 0; i < scales.size() && i < targets.size(); ++i) {
        const float d = targets[i] - scales[i];
        if (std::fabs(d) < 0.002f) {
            scales[i] = targets[i];
        } else {
            scales[i] += d * k;
            moving = true;
        }
    }
    Paint();
    if (!moving) {
        KillTimer(hwnd, kAnimTimer);
        animating = false;
        // Back at rest and the pointer gone: the window shrinks to the pill.
        if (!pointerActive) SetExpanded(false);
    }
}

// A press on a pinned icon may become a drag; anything else is a plain click (see WM_LBUTTONUP).
void Dock::Impl::BeginPress(int index, float layoutX) {
    pressed = -1;
    dragging = false;
    if (settings->Bool("dock.lock_drag") || index < 0 || index >= static_cast<int>(items.size())) return;
    if (!items[static_cast<size_t>(index)].pinned) return;
    pressed = index;
    pressX = layoutX;
    SetCapture(hwnd);
}

// The icon follows the pointer; the pinned icons around it step aside, so the gap shows where it lands.
void Dock::Impl::MoveDrag(float layoutX) {
    if (pressed < 0) return;
    if (!dragging) {
        if (std::fabs(layoutX - pressX) < kDragStartDip) return;
        dragging = true;
        preview.Hide();
        StopPreviewTimer();
        hover = -1;
        shownHover = -1;
        scales.assign(items.size(), 1.0f);
        targets = scales;
    }
    dragX = layoutX;
    const int pinned = PinnedCount();
    int target = pressed;
    for (int i = 0; i < pinned; ++i) {
        const float centre = (layout.icon[static_cast<size_t>(i)].left + layout.icon[static_cast<size_t>(i)].right) / 2.0f;
        if (i < pressed && layoutX < centre) { target = i; break; }
        if (i > pressed && layoutX > centre) target = i;
    }
    if (target != pressed) {
        core::DockItem moved = std::move(items[static_cast<size_t>(pressed)]);
        items.erase(items.begin() + pressed);
        items.insert(items.begin() + target, std::move(moved));
        pressed = target;
    }
    Paint();
}

// Letting go drops the icon where it is; losing the capture (Esc, another window) puts it back.
void Dock::Impl::EndPress(bool commit) {
    const bool wasDragging = dragging;
    pressed = -1;
    dragging = false;
    if (GetCapture() == hwnd) ReleaseCapture();
    if (!wasDragging) return;
    if (commit) {
        pins.clear();
        for (const core::DockItem& item : items) {
            if (item.pinned) pins.push_back(item.entry);
        }
        SavePins();
    }
    items.clear(); // rebuilt from the pins, so the icon settles
    Refresh();
}

void Dock::Impl::OnClick(int index) {
    preview.Hide();
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    const core::DockItem& item = items[static_cast<size_t>(index)];
    if (item.trash) {
        if (openFolder) openFolder(platform::kRecycleBinView);
        else ShellExecuteW(nullptr, L"open", L"shell:RecycleBinFolder", nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }
    switch (core::ClickAction(item)) {
    case core::DockClick::Launch: {
        const std::wstring entry = item.entry;
        // ShellExecute can take a while for a Store app; never on the UI thread.
        std::thread([entry] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            platform::LaunchApp(entry);
            if (SUCCEEDED(com)) CoUninitialize();
        }).detach();
        break;
    }
    case core::DockClick::Activate:
        platform::ActivateWindow(reinterpret_cast<HWND>(item.windows.front()));
        break;
    case core::DockClick::Minimise:
        platform::PerformWindowAction(reinterpret_cast<HWND>(item.windows.front()), core::WindowAction::Minimize);
        break;
    case core::DockClick::Cycle:
        platform::ActivateWindow(reinterpret_cast<HWND>(item.windows[1]));
        break;
    }
    Refresh();
}

void Dock::Impl::OnContextMenu(int index, POINT screen) {
    if (index >= static_cast<int>(items.size()) || layout.icon.empty() || dragging) return;
    preview.Hide();
    const bool locked = settings->Bool("dock.lock_drag");
    const MenuItem lock{kLockDrag, locked ? Tr(L"Unlock icon order") : Tr(L"Lock icon order")};

    if (index < 0) {
        // The empty part of the pill: the only thing to do there is the lock.
        RECT window{};
        GetWindowRect(hwnd, &window);
        menu.ShowAbove({lock}, screen.x, window.top + Px(OriginY()) - Px(14.0f), platform::MonitorRect(hwnd),
                       [this, locked](int id) {
                           if (id == kLockDrag) settings->SetBool("dock.lock_drag", !locked);
                       });
        Paint();
        return;
    }

    const core::DockItem item = items[static_cast<size_t>(index)];

    std::vector<MenuItem> rows;
    rows.push_back({kOpen, item.running() ? Tr(L"Show") : Tr(L"Open")});
    if (item.trash) {
        rows.push_back({0, L"", true});
        MenuItem empty{kEmptyBin, Tr(L"Empty Recycle Bin")};
        empty.danger = true;
        rows.push_back(empty);
    } else {
        rows.push_back({0, L"", true});
        rows.push_back({kPin, item.pinned ? Tr(L"Remove from Dock") : Tr(L"Keep in Dock")});
    }
    rows.push_back({0, L"", true});
    rows.push_back(lock);
    if (item.running()) {
        rows.push_back({0, L"", true});
        MenuItem close{kClose, item.windows.size() > 1 ? Tr(L"Close all windows") : Tr(L"Close window")};
        close.danger = true;
        rows.push_back(close);
    }

    // Above the pill, centred on the icon.
    RECT window{};
    GetWindowRect(hwnd, &window);
    const ui::DockFrame plain = ui::ArrangeFrame(layout, std::vector<float>(layout.icon.size(), 1.0f));
    const D2D1_RECT_F icon = plain.icon[static_cast<size_t>(index)];
    const int anchorX = window.left + Px(OriginX() + (icon.left + icon.right) / 2.0f);
    const int bottomY = window.top + Px(OriginY()) - Px(14.0f);

    menu.ShowAbove(std::move(rows), anchorX, bottomY, platform::MonitorRect(hwnd), [this, item, locked](int id) {
        switch (id) {
        case kLockDrag:
            settings->SetBool("dock.lock_drag", !locked);
            break;
        case kOpen:
            if (item.running()) {
                platform::ActivateWindow(reinterpret_cast<HWND>(item.windows.front()));
            } else {
                const auto found = std::find_if(items.begin(), items.end(), [&](const core::DockItem& i) { return core::SameEntry(i.entry, item.entry); });
                if (found != items.end()) OnClick(static_cast<int>(found - items.begin()));
            }
            break;
        case kEmptyBin:
            // Windows asks first and shows its own progress; the dock must not wait for it.
            std::thread([] {
                const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                platform::EmptyRecycleBin(nullptr);
                if (SUCCEEDED(com)) CoUninitialize();
            }).detach();
            break;
        case kPin:
            pins = core::TogglePin(pins, item.entry);
            SavePins();
            items.clear(); // rebuilt below, so the pin shows at once
            Refresh();
            break;
        case kClose:
            for (const unsigned long long window : item.windows) {
                platform::PerformWindowAction(reinterpret_cast<HWND>(window), core::WindowAction::Close);
            }
            break;
        default:
            break;
        }
    });
    Paint(); // the name label gives way to the menu
}

LRESULT CALLBACK Dock::Impl::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* self = static_cast<Impl*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        self->hwnd = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, wParam, lParam);

    const auto toDip = [&](LPARAM point) {
        const float scale = self->Dpi() / 96.0f;
        return D2D1::Point2F(GET_X_LPARAM(point) / scale, GET_Y_LPARAM(point) / scale);
    };

    switch (message) {
    case WM_TIMER:
        if (wParam == kPollTimer && self->running) {
            self->UpdateFullscreen();
            self->Refresh();
        } else if (wParam == kSettleTimer) {
            KillTimer(window, kSettleTimer);
            if (self->running) self->Paint();
        } else if (wParam == kAnimTimer && self->running) {
            self->Animate();
        } else if (wParam == kPreviewTimer && self->running) {
            // The pointer has rested on a running app long enough: its card opens.
            const auto rested = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - self->hoverSince).count();
            if (self->pointerActive && self->hover >= 0 && rested >= kPreviewDelayMs) self->ShowPreview(self->hover);
        }
        return 0;
    case kIconsReady:
        self->Paint();
        return 0;
    case WM_MOUSEMOVE: {
        if (!self->tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            self->tracking = TrackMouseEvent(&track) != FALSE;
        }
        D2D1_POINT_2F point = toDip(lParam);
        if (self->pressed >= 0) {
            self->MoveDrag(point.x - self->OriginX());
            if (self->dragging) return 0;
        }
        if (!self->InHitZone(point)) {
            // The clear part of the big window, or the shadow of the small one: not the Dock's.
            if (self->pointerActive) self->ClearPointer();
            return 0;
        }
        if (!self->expanded) {
            self->SetExpanded(true);
            POINT cursor{};
            GetCursorPos(&cursor);
            ScreenToClient(window, &cursor);
            const float scale = self->Dpi() / 96.0f;
            point = D2D1::Point2F(cursor.x / scale, cursor.y / scale);
        }
        self->SetPointer(point.x - self->OriginX(), point.y - self->OriginY());
        return 0;
    }
    case WM_MOUSELEAVE:
        self->tracking = false;
        self->ClearPointer();
        return 0;
    case WM_LBUTTONDOWN: {
        const D2D1_POINT_2F point = toDip(lParam);
        self->BeginPress(self->ItemAtPoint(point), point.x - self->OriginX());
        return 0;
    }
    case WM_LBUTTONUP:
        if (self->dragging) {
            self->EndPress(true); // dropped: no click
            return 0;
        }
        self->EndPress(false);
        self->OnClick(self->ItemAtPoint(toDip(lParam)));
        return 0;
    case WM_CAPTURECHANGED:
        if (self->dragging) self->EndPress(false);
        return 0;
    case WM_RBUTTONUP: {
        POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(window, &screen);
        const D2D1_POINT_2F point = toDip(lParam);
        if (self->InHitZone(point)) {
            // The margins and the gaps between icons belong to a neighbour for hovering, but a right click there
            // is on the Dock itself, not on an app.
            int index = self->ItemAtPoint(point);
            if (index >= 0 && index < static_cast<int>(self->layout.icon.size())) {
                const D2D1_RECT_F r = self->Frame().icon[static_cast<size_t>(index)];
                const float x = point.x - self->OriginX(), y = point.y - self->OriginY();
                if (x < r.left || x > r.right || y < r.top || y > r.bottom) index = -1;
            }
            self->OnContextMenu(index, screen);
        }
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_SETTINGCHANGE:
        // Explorer recomputes the work area now and then; the Dock takes its edge back.
        if (wParam == SPI_SETWORKAREA && self->running && !self->layout.icon.empty()) {
            platform::ReserveBottomOfPrimary(self->Px(ui::DockReservedDip(self->layout)));
        }
        return 0;
    case WM_DISPLAYCHANGE:
        self->surface.Detach(*self->device);
        self->bitmaps.clear();
        self->Relayout();
        return 0;
    case WM_DPICHANGED:
        self->surface.Detach(*self->device);
        self->bitmaps.clear();
        self->Relayout();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

Dock::Dock() : impl_(std::make_unique<Impl>()) {}

Dock::~Dock() { Stop(); }

bool Dock::Start(HINSTANCE instance, gfx::Device& device, platform::SettingsStore& settings, platform::WindowsTaskbar* taskbar,
                 platform::Media* media) {
    if (impl_->running) return true;
    if (!settings.Bool("dock.enabled")) {
        core::Log(L"dock: disabled by dock.enabled");
        return false;
    }
    impl_->instance = instance;
    impl_->device = &device;
    impl_->settings = &settings;
    impl_->taskbar = taskbar;
    impl_->pins = core::ParseDockPins(settings.Text(kPinsKey));
    if (!impl_->Create()) {
        core::Log(L"dock: window could not be created");
        return false;
    }
    impl_->running = true;
    Impl* impl = impl_.get();
    if (!impl->preview.Create(instance, device, media, [impl] { return impl->pointerActive; })) {
        core::Log(L"dock: the preview card could not be created");
    }
    if (!impl->menu.Create(instance, device, true)) core::Log(L"dock: the context menu could not be created");
    if (taskbar) taskbar->SetBottomOwned(true);
    impl_->trashChecked = {};
    impl_->items.clear(); // a restart after Stop keeps the old layout, and Refresh would see nothing to lay out
    impl_->Refresh();
    SetTimer(impl_->hwnd, kPollTimer, kPollMs, nullptr);
    core::Log(L"dock: started with %zu pinned apps", impl_->pins.size());
    return true;
}

void Dock::SetOpenFolder(std::function<void(const std::wstring&)> open) { impl_->openFolder = std::move(open); }

void Dock::Reload() {
    if (!impl_->running) return;
    impl_->trashChecked = {}; // look at the bin again
    impl_->items.clear(); // so the next Refresh lays out again whatever changed
    impl_->Refresh();
    impl_->Paint();
}

void Dock::Repaint() {
    if (impl_->running) impl_->Paint();
}

void Dock::Stop() {
    if (!impl_->running) return;
    impl_->running = false;
    impl_->bank->window = nullptr;
    KillTimer(impl_->hwnd, kPollTimer);
    KillTimer(impl_->hwnd, kAnimTimer);
    KillTimer(impl_->hwnd, kPreviewTimer);
    impl_->menu.Destroy();
    impl_->preview.Destroy();
    // The edge goes back before the window does, so nothing is left reserved for a Dock that is gone.
    platform::ReleaseBottomOfPrimary();
    if (impl_->taskbar) impl_->taskbar->SetBottomOwned(false);
    impl_->surface.Detach(*impl_->device);
    impl_->bitmaps.clear();
    DestroyWindow(impl_->hwnd);
    impl_->hwnd = nullptr;
    core::Log(L"dock: stopped");
}

} // namespace bruma::shell

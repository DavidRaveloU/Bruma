#include "shell/dock.h"

#include <d2d1_3.h>
#include <shellapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cwctype>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/dock_model.h"
#include "core/log.h"
#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/app_icon.h"
#include "platform/app_index.h"
#include "platform/appbar.h"
#include "platform/display.h"
#include "platform/focus.h"
#include "platform/open_windows.h"
#include "platform/settings_store.h"
#include "platform/window_actions.h"
#include "platform/windows_taskbar.h"
#include "platform/work_area.h"
#include "ui/dock_layout.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

namespace {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

constexpr wchar_t kClassName[] = L"BrumaDock";
constexpr UINT_PTR kPollTimer = 1;
constexpr UINT kPollMs = 500;
constexpr UINT kIconsReady = WM_APP + 1;
constexpr int kIconRequestPx = 96;
constexpr float kHoverScale = 1.14f;
constexpr float kDotRadiusDip = 2.5f;
constexpr char kPinsKey[] = "dock.pinned";

enum MenuCommand : UINT { kOpen = 1, kPin, kClose };

// Where the visible part of an icon is, so that every icon fills the same square however much
// transparent margin the app gave it, and what to put behind it when its shape is not a square
// (a round icon): the average colour of what it draws.
struct IconShape {
    float x = 0.0f, y = 0.0f, side = 0.0f; // source square, in the icon's own pixels
    D2D1_COLOR_F backdrop{};
    bool needsBackdrop = false;
};

IconShape AnalyseIcon(const platform::AppIconPixels& icon) {
    const int n = icon.size;
    IconShape shape;
    shape.side = static_cast<float>(n);
    if (n <= 0 || icon.bgra.size() < static_cast<size_t>(n) * n * 4) return shape;
    const auto alphaAt = [&](int x, int y) { return icon.bgra[(static_cast<size_t>(y) * n + x) * 4 + 3]; };

    int left = n, top = n, right = -1, bottom = -1;
    double r = 0, g = 0, b = 0, weight = 0;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            const unsigned char a = alphaAt(x, y);
            if (a < 24) continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
            if (a >= 200) {
                const unsigned char* px = &icon.bgra[(static_cast<size_t>(y) * n + x) * 4];
                r += px[2] * 255.0 / a;
                g += px[1] * 255.0 / a;
                b += px[0] * 255.0 / a;
                weight += 1;
            }
        }
    }
    if (right < left || bottom < top) return shape;

    // A square around the visible part, kept inside the image.
    const int side = std::min(n, std::max(right - left, bottom - top) + 1);
    const int x0 = std::clamp((left + right + 1 - side) / 2, 0, n - side);
    const int y0 = std::clamp((top + bottom + 1 - side) / 2, 0, n - side);
    shape.x = static_cast<float>(x0);
    shape.y = static_cast<float>(y0);
    shape.side = static_cast<float>(side);

    // A corner that is not drawn means the shape is not a square.
    const int inset = std::max(1, side / 16);
    shape.needsBackdrop = alphaAt(x0 + inset, y0 + inset) < 200 || alphaAt(x0 + side - 1 - inset, y0 + inset) < 200 ||
                          alphaAt(x0 + inset, y0 + side - 1 - inset) < 200 ||
                          alphaAt(x0 + side - 1 - inset, y0 + side - 1 - inset) < 200;
    if (weight > 0) shape.backdrop = D2D1::ColorF(static_cast<float>(r / weight / 255.0), static_cast<float>(g / weight / 255.0), static_cast<float>(b / weight / 255.0));
    return shape;
}

// The icons the worker threads have fetched, shared with the window so that a thread that
// finishes after the Dock closed has somewhere safe to write.
struct IconBank {
    std::mutex mutex;
    std::map<std::wstring, std::shared_ptr<const platform::AppIconPixels>> icons; // null: the shell has none
    std::map<std::wstring, IconShape> shapes;
    std::vector<std::wstring> asked;
    std::atomic<HWND> window{nullptr};
};

std::wstring Key(const std::wstring& entry) {
    std::wstring key = entry;
    for (wchar_t& c : key) c = static_cast<wchar_t>(towlower(c));
    return key;
}

bool IsAppsFolderEntry(const std::wstring& entry) { return entry.rfind(L"shell:AppsFolder\\", 0) == 0; }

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

    std::vector<std::wstring> pins;
    std::vector<std::wstring> openOrder;
    std::vector<core::DockItem> items;
    ui::DockLayout layout;
    std::shared_ptr<IconBank> bank = std::make_shared<IconBank>();
    int hover = -1;
    bool tracking = false;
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

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_ALREADY_EXISTS) return false;

    // Never takes the focus: a click on the Dock must not steal it from the app being used.
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP, kClassName,
                           L"BrumaDock", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd != nullptr;
}

// What is open now, laid out; repainted only when something the user would see changed.
void Dock::Impl::Refresh() {
    std::vector<core::DockItem> next = core::BuildDockItems(pins, platform::ListOpenWindows(), openOrder);
    const auto same = [](const core::DockItem& a, const core::DockItem& b) {
        return a.entry == b.entry && a.pinned == b.pinned && a.active == b.active && a.windows == b.windows;
    };
    if (next.size() == items.size() && std::equal(next.begin(), next.end(), items.begin(), same)) return;
    items = std::move(next);
    Relayout();
}

void Dock::Impl::Relayout() {
    const RECT monitor = platform::MonitorRect(hwnd);
    const float scale = Dpi() / 96.0f;
    const float available = static_cast<float>(monitor.right - monitor.left) / scale - 2.0f * ui::kDockMarginDip;
    const int pinned = static_cast<int>(std::count_if(items.begin(), items.end(), [](const core::DockItem& i) { return i.pinned; }));
    layout = ui::ComputeDockLayout(static_cast<int>(items.size()), pinned, available);
    hover = -1;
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
    const int width = Px(layout.widthDip);
    const int height = Px(layout.heightDip);
    const int left = monitor.left + ((monitor.right - monitor.left) - width) / 2;
    const int top = monitor.bottom - Px(ui::kDockMarginDip) - height;
    SetWindowPos(hwnd, HWND_TOPMOST, left, top, width, height,
                 SWP_NOACTIVATE | (hiddenForFullscreen ? SWP_HIDEWINDOW : SWP_SHOWWINDOW));
    platform::ReserveBottomOfPrimary(Px(ui::DockReservedDip(layout)));
}

// A fullscreen app (a game, a video) has the whole screen; the Dock steps aside like the bar.
void Dock::Impl::UpdateFullscreen() {
    const bool fullscreen = platform::ForegroundIsFullscreen(hwnd);
    if (fullscreen == hiddenForFullscreen) return;
    hiddenForFullscreen = fullscreen;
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
    std::vector<std::wstring> wanted;
    {
        std::lock_guard<std::mutex> lock(bank->mutex);
        for (const core::DockItem& item : items) {
            const std::wstring key = Key(item.entry);
            if (std::find(bank->asked.begin(), bank->asked.end(), key) != bank->asked.end()) continue;
            bank->asked.push_back(key);
            wanted.push_back(item.entry);
        }
    }
    if (wanted.empty()) return;
    bank->window = hwnd;
    std::thread([bank = bank, wanted = std::move(wanted)] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        for (const std::wstring& entry : wanted) {
            std::shared_ptr<const platform::AppIconPixels> icon = platform::AppIconForItem(entry, kIconRequestPx);
            const IconShape shape = icon ? AnalyseIcon(*icon) : IconShape{};
            {
                std::lock_guard<std::mutex> lock(bank->mutex);
                if (icon) bank->shapes[Key(entry)] = shape;
                bank->icons[Key(entry)] = std::move(icon);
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
        return;
    }

    surface.Draw(*device, [&](ID2D1DeviceContext* context, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> background, border, tile, text, dim, hot;
        context->CreateSolidColorBrush(D2D1::ColorF(th::BarBg.r, th::BarBg.g, th::BarBg.b, 0.94f), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::GroupBg, tile.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::HoverBg, hot.GetAddressOf());

        const float half = 0.5f;
        const D2D1_ROUNDED_RECT pill = ui::RoundedRect(D2D1::RectF(half, half, width - half, height - half), ui::kDockRadiusDip);
        ui::FillPill(context, background.Get(), pill);
        ui::StrokePill(context, border.Get(), pill, 1.0f);

        if (layout.separatorX >= 0.0f) {
            context->DrawLine(D2D1::Point2F(layout.separatorX, ui::kDockPadTopDip + 4.0f),
                              D2D1::Point2F(layout.separatorX, ui::kDockPadTopDip + layout.iconDip - 4.0f), border.Get(), 1.0f);
        }

        for (size_t i = 0; i < items.size() && i < layout.icon.size(); ++i) {
            const core::DockItem& item = items[i];
            D2D1_RECT_F rect = layout.icon[i];
            const bool hovered = hover == static_cast<int>(i);
            if (hovered) {
                // Lifts toward the pointer: grows about the bottom middle, so it rises instead of sinking.
                const float grow = (kHoverScale - 1.0f) * layout.iconDip;
                rect = D2D1::RectF(rect.left - grow / 2.0f, rect.top - grow, rect.right + grow / 2.0f, rect.bottom);
            }

            std::shared_ptr<const platform::AppIconPixels> pixels;
            bool known = false;
            IconShape shape;
            {
                std::lock_guard<std::mutex> lock(bank->mutex);
                const auto found = bank->icons.find(Key(item.entry));
                if (found != bank->icons.end()) {
                    known = true;
                    pixels = found->second;
                    const auto analysed = bank->shapes.find(Key(item.entry));
                    if (analysed != bank->shapes.end()) shape = analysed->second;
                }
            }
            ComPtr<ID2D1Bitmap> bitmap;
            if (pixels && pixels->size > 0) {
                context->CreateBitmap(D2D1::SizeU(pixels->size, pixels->size), pixels->bgra.data(), pixels->size * 4,
                                      D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
                                      bitmap.GetAddressOf());
            }
            if (bitmap) {
                // Every icon is the same rounded square: the visible part fills it, and a round icon
                // sits on a backdrop of its own colour.
                ComPtr<ID2D1Factory> factory;
                context->GetFactory(factory.GetAddressOf());
                ComPtr<ID2D1RoundedRectangleGeometry> clip;
                const float radius = (rect.right - rect.left) * 0.22f;
                factory->CreateRoundedRectangleGeometry(D2D1::RoundedRect(rect, radius, radius), clip.GetAddressOf());
                context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), clip.Get()), nullptr);
                if (shape.needsBackdrop) {
                    ComPtr<ID2D1SolidColorBrush> backdrop;
                    context->CreateSolidColorBrush(shape.backdrop, backdrop.GetAddressOf());
                    context->FillRectangle(rect, backdrop.Get());
                }
                const float n = static_cast<float>(pixels->size);
                const D2D1_RECT_F source = shape.side > 0.0f ? D2D1::RectF(shape.x, shape.y, shape.x + shape.side, shape.y + shape.side) : D2D1::RectF(0, 0, n, n);
                context->DrawBitmap(bitmap.Get(), rect, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC, &source);
                context->PopLayer();
            } else {
                // Not here yet, or the shell has no icon: a tile with the first letter.
                ui::FillPill(context, hovered ? hot.Get() : tile.Get(), ui::RoundedRect(rect, layout.iconDip * 0.22f));
                if (known && !item.label.empty()) {
                    const wchar_t letter[2] = {static_cast<wchar_t>(towupper(item.label[0])), L'\0'};
                    context->DrawText(letter, 1, initial.Get(), rect, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }

            if (item.running()) {
                const D2D1_POINT_2F dot = layout.DotCentre(static_cast<int>(i));
                context->FillEllipse(D2D1::Ellipse(dot, kDotRadiusDip, kDotRadiusDip), item.active ? text.Get() : dim.Get());
            }
        }
    });
}

void Dock::Impl::SavePins() {
    settings->Set(kPinsKey, core::FormatDockPins(pins));
}

void Dock::Impl::OnClick(int index) {
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    const core::DockItem& item = items[static_cast<size_t>(index)];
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
    if (index < 0 || index >= static_cast<int>(items.size())) return;
    const core::DockItem item = items[static_cast<size_t>(index)];
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kOpen, item.running() ? L"Show" : L"Open");
    AppendMenuW(menu, MF_STRING, kPin, item.pinned ? L"Remove from Dock" : L"Keep in Dock");
    if (item.running()) AppendMenuW(menu, MF_STRING, kClose, item.windows.size() > 1 ? L"Close all windows" : L"Close");

    // A menu closes on a click elsewhere only if its owner is the foreground window.
    platform::BringToFront(hwnd);
    const UINT chosen = static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_BOTTOMALIGN | TPM_CENTERALIGN,
                                                         screen.x, screen.y, 0, hwnd, nullptr));
    DestroyMenu(menu);
    PostMessageW(hwnd, WM_NULL, 0, 0);

    switch (chosen) {
    case kOpen:
        OnClick(index);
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
        const D2D1_POINT_2F point = toDip(lParam);
        const int index = self->layout.ItemAt(point.x, point.y);
        if (index != self->hover) {
            self->hover = index;
            self->Paint();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        self->tracking = false;
        if (self->hover != -1) {
            self->hover = -1;
            self->Paint();
        }
        return 0;
    case WM_LBUTTONUP: {
        const D2D1_POINT_2F point = toDip(lParam);
        self->OnClick(self->layout.ItemAt(point.x, point.y));
        return 0;
    }
    case WM_RBUTTONUP: {
        const D2D1_POINT_2F point = toDip(lParam);
        POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(window, &screen);
        self->OnContextMenu(self->layout.ItemAt(point.x, point.y), screen);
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
        self->Relayout();
        return 0;
    case WM_DPICHANGED:
        self->surface.Detach(*self->device);
        self->Relayout();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

Dock::Dock() : impl_(std::make_unique<Impl>()) {}

Dock::~Dock() { Stop(); }

bool Dock::Start(HINSTANCE instance, gfx::Device& device, platform::SettingsStore& settings, platform::WindowsTaskbar* taskbar) {
    if (impl_->running) return true;
    if (!settings.GetBool("dock.enabled", true)) {
        core::Log(L"dock: disabled by dock.enabled");
        return false;
    }
    impl_->instance = instance;
    impl_->device = &device;
    impl_->settings = &settings;
    impl_->taskbar = taskbar;
    impl_->pins = core::ParseDockPins(settings.Get(kPinsKey));
    if (!impl_->Create()) {
        core::Log(L"dock: window could not be created");
        return false;
    }
    impl_->running = true;
    if (taskbar) taskbar->SetBottomOwned(true);
    impl_->Refresh();
    SetTimer(impl_->hwnd, kPollTimer, kPollMs, nullptr);
    core::Log(L"dock: started with %zu pinned apps", impl_->pins.size());
    return true;
}

void Dock::Stop() {
    if (!impl_->running) return;
    impl_->running = false;
    impl_->bank->window = nullptr;
    KillTimer(impl_->hwnd, kPollTimer);
    // The edge goes back before the window does, so nothing is left reserved for a Dock that is gone.
    platform::ReleaseBottomOfPrimary();
    if (impl_->taskbar) impl_->taskbar->SetBottomOwned(false);
    impl_->surface.Detach(*impl_->device);
    DestroyWindow(impl_->hwnd);
    impl_->hwnd = nullptr;
    core::Log(L"dock: stopped");
}

} // namespace bruma::shell

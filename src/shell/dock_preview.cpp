#include "shell/dock_preview.h"

#include <d2d1_3.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

#include "core/log.h"
#include "core/media.h"
#include "gfx/device.h"
#include "gfx/surface.h"
#include "platform/media.h"
#include "platform/open_windows.h"
#include "platform/window_actions.h"
#include "ui/glass.h"
#include "ui/preview_layout.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

namespace {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

constexpr wchar_t kClassName[] = L"BrumaDockPreview";
constexpr UINT_PTR kTickTimer = 1;
constexpr UINT kTickMs = 80;
constexpr long long kLeaveGraceMs = 260;
// Room around the card for its shadow, inside the window.
constexpr float kShadowDip = 24.0f;

constexpr wchar_t kGlyphClose[] = L"";
constexpr wchar_t kGlyphPrevious[] = L"";
constexpr wchar_t kGlyphNext[] = L"";
constexpr wchar_t kGlyphPlay[] = L"";
constexpr wchar_t kGlyphPause[] = L"";

D2D1_RECT_F Shift(const D2D1_RECT_F& rect, float dx, float dy) {
    return D2D1::RectF(rect.left + dx, rect.top + dy, rect.right + dx, rect.bottom + dy);
}

std::wstring TitleOf(HWND window) {
    wchar_t text[256] = {};
    GetWindowTextW(window, text, 256);
    return text;
}

} // namespace

struct DockPreview::Impl {
    HINSTANCE instance = nullptr;
    gfx::Device* device = nullptr;
    platform::Media* media = nullptr;
    std::function<bool()> pointerOnDock;
    HWND hwnd = nullptr;
    gfx::Surface surface;
    ComPtr<IDWriteFactory> dwrite;
    ComPtr<IDWriteTextFormat> titleFormat, nameFormat, artistFormat, glyphFormat;

    PreviewRequest request;
    std::vector<HWND> windows;
    std::vector<std::wstring> titles;
    std::vector<HTHUMBNAIL> thumbs;
    bool hasMedia = false;
    core::MediaSource source;
    ui::PreviewLayout layout;
    ui::PreviewTarget hot;
    bool visible = false;
    bool tracking = false;
    std::chrono::steady_clock::time_point lastInside;

    float Dpi() const {
        const UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 0;
        return dpi ? static_cast<float>(dpi) : 96.0f;
    }
    int Px(float dip) const { return static_cast<int>(std::lround(dip * Dpi() / 96.0f)); }

    bool Create();
    void Load(const PreviewRequest& next);
    void RefreshMedia();
    void Layout(bool reregisterThumbs);
    void ClearThumbs();
    void PlaceThumbs();
    void Paint();
    void Tick();
    void Hide();
    void Click();
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
};

bool DockPreview::Impl::Create() {
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite.GetAddressOf())))) {
        return false;
    }
    const auto format = [&](ComPtr<IDWriteTextFormat>& out, const wchar_t* family, DWRITE_FONT_WEIGHT weight, float size) {
        if (FAILED(dwrite->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                            size, L"en-us", out.GetAddressOf()))) {
            return false;
        }
        out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        out->SetTrimming(&trimming, nullptr);
        return true;
    };
    if (!format(titleFormat, th::UiFont, DWRITE_FONT_WEIGHT_NORMAL, 12.5f) ||
        !format(nameFormat, th::UiFont, DWRITE_FONT_WEIGHT_SEMI_BOLD, 13.5f) ||
        !format(artistFormat, th::UiFont, DWRITE_FONT_WEIGHT_NORMAL, 12.0f) ||
        !format(glyphFormat, th::IconFont, DWRITE_FONT_WEIGHT_NORMAL, 15.0f)) {
        return false;
    }
    glyphFormat->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP, kClassName,
                           L"BrumaDockPreview", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd != nullptr;
}

void DockPreview::Impl::RefreshMedia() {
    hasMedia = false;
    if (!media) return;
    const std::vector<core::MediaSource> sources = media->Sources();
    const int index = core::SourceForEntry(request.entry, sources);
    if (index < 0) return;
    hasMedia = true;
    source = sources[static_cast<size_t>(index)];
}

void DockPreview::Impl::ClearThumbs() {
    for (HTHUMBNAIL thumb : thumbs) {
        if (thumb) DwmUnregisterThumbnail(thumb);
    }
    thumbs.clear();
}

// A live image of each window, drawn by the compositor straight into the card.
void DockPreview::Impl::PlaceThumbs() {
    ClearThumbs();
    for (size_t i = 0; i < windows.size() && i < layout.cards.size(); ++i) {
        HTHUMBNAIL thumb = nullptr;
        if (SUCCEEDED(DwmRegisterThumbnail(hwnd, windows[i], &thumb)) && thumb) {
            const D2D1_RECT_F& rect = layout.cards[i].thumb;
            DWM_THUMBNAIL_PROPERTIES properties{};
            properties.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_VISIBLE | DWM_TNP_OPACITY | DWM_TNP_SOURCECLIENTAREAONLY;
            properties.rcDestination = {Px(kShadowDip + rect.left), Px(kShadowDip + rect.top), Px(kShadowDip + rect.right),
                                        Px(kShadowDip + rect.bottom)};
            properties.fVisible = TRUE;
            properties.opacity = 255;
            properties.fSourceClientAreaOnly = FALSE;
            DwmUpdateThumbnailProperties(thumb, &properties);
        }
        thumbs.push_back(thumb);
    }
}

void DockPreview::Impl::Layout(bool reregisterThumbs) {
    std::vector<ui::PreviewWindowSize> sizes;
    for (HWND window : windows) {
        RECT rect{};
        if (IsIconic(window)) {
            WINDOWPLACEMENT placement{sizeof(placement)};
            if (GetWindowPlacement(window, &placement)) rect = placement.rcNormalPosition;
        } else {
            GetWindowRect(window, &rect);
        }
        sizes.push_back({static_cast<float>(rect.right - rect.left), static_cast<float>(rect.bottom - rect.top)});
    }
    const float scale = Dpi() / 96.0f;
    const float available = static_cast<float>(request.monitor.right - request.monitor.left) / scale - 2.0f * kShadowDip - 16.0f;
    layout = ui::ComputePreviewLayout(sizes, hasMedia, available);

    const int width = Px(layout.widthDip + 2.0f * kShadowDip);
    const int height = Px(layout.heightDip + 2.0f * kShadowDip);
    const int margin = Px(8.0f);
    const int left = std::clamp(request.anchorX - width / 2, static_cast<int>(request.monitor.left) + margin,
                                std::max(static_cast<int>(request.monitor.left) + margin,
                                         static_cast<int>(request.monitor.right) - margin - width));
    const int top = request.bottomY - height + Px(kShadowDip);
    SetWindowPos(hwnd, HWND_TOPMOST, left, top, width, height, SWP_NOACTIVATE);
    if (reregisterThumbs) PlaceThumbs();
}

void DockPreview::Impl::Load(const PreviewRequest& next) {
    const bool same = visible && next.entry == request.entry && next.windows == request.windows;
    request = next;
    windows.clear();
    for (unsigned long long handle : next.windows) {
        HWND window = reinterpret_cast<HWND>(handle);
        if (IsWindow(window)) windows.push_back(window);
    }
    titles.clear();
    for (HWND window : windows) titles.push_back(TitleOf(window));
    RefreshMedia();
    if (windows.empty() && !hasMedia) {
        Hide();
        return;
    }
    hot = {};
    Layout(!same);
    if (!visible) {
        visible = true;
        lastInside = std::chrono::steady_clock::now();
        SetTimer(hwnd, kTickTimer, kTickMs, nullptr);
    }
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    Paint();
}

void DockPreview::Impl::Hide() {
    if (!hwnd) return;
    visible = false;
    KillTimer(hwnd, kTickTimer);
    ClearThumbs();
    ShowWindow(hwnd, SW_HIDE);
}

// Stays open while the pointer is on the Dock, on the card, or crossing the gap between them.
void DockPreview::Impl::Tick() {
    if (!visible) return;
    POINT cursor{};
    GetCursorPos(&cursor);
    RECT window{};
    GetWindowRect(hwnd, &window);
    const int shadow = Px(kShadowDip), slack = Px(6.0f);
    const RECT card{window.left + shadow - slack, window.top + shadow - slack, window.right - shadow + slack, window.bottom - shadow + slack};
    const RECT corridor{window.left + shadow, window.bottom - shadow, window.right - shadow, std::max<int>(window.bottom, request.dockTopY)};
    const auto now = std::chrono::steady_clock::now();
    if (PtInRect(&card, cursor) || PtInRect(&corridor, cursor) || (pointerOnDock && pointerOnDock())) {
        lastInside = now;
    } else if (std::chrono::duration_cast<std::chrono::milliseconds>(now - lastInside).count() > kLeaveGraceMs) {
        Hide();
        return;
    }

    // Windows that closed drop out, and a title or a track that changed repaints.
    std::vector<HWND> alive;
    for (HWND w : windows) {
        if (IsWindow(w)) alive.push_back(w);
    }
    const bool hadMedia = hasMedia;
    const core::MediaSource before = source;
    RefreshMedia();
    if (alive.size() != windows.size() || hadMedia != hasMedia) {
        windows = alive;
        if (windows.empty() && !hasMedia) {
            Hide();
            return;
        }
        titles.clear();
        for (HWND w : windows) titles.push_back(TitleOf(w));
        Layout(true);
        Paint();
        return;
    }
    std::vector<std::wstring> now_titles;
    for (HWND w : windows) now_titles.push_back(TitleOf(w));
    if (now_titles != titles || before.title != source.title || before.artist != source.artist || before.playing != source.playing) {
        titles = std::move(now_titles);
        Paint();
    }
}

void DockPreview::Impl::Click() {
    switch (hot.kind) {
    case ui::PreviewHit::Card:
        if (hot.index >= 0 && hot.index < static_cast<int>(windows.size())) {
            platform::ActivateWindow(windows[static_cast<size_t>(hot.index)]);
            Hide();
        }
        break;
    case ui::PreviewHit::Close:
        if (hot.index >= 0 && hot.index < static_cast<int>(windows.size())) {
            platform::PerformWindowAction(windows[static_cast<size_t>(hot.index)], core::WindowAction::Close);
        }
        break;
    case ui::PreviewHit::Previous:
        if (media && hasMedia) media->Previous(source.id);
        break;
    case ui::PreviewHit::PlayPause:
        if (media && hasMedia) media->PlayPause(source.id);
        break;
    case ui::PreviewHit::Next:
        if (media && hasMedia) media->Next(source.id);
        break;
    case ui::PreviewHit::None:
        break;
    }
}

void DockPreview::Impl::Paint() {
    if (!device || !hwnd || !visible) return;
    RECT client{};
    GetClientRect(hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;
    if (!surface.Valid()) {
        if (!surface.Attach(*device, hwnd, client.right, client.bottom, Dpi())) return;
    } else if (!surface.Resize(*device, client.right, client.bottom)) {
        return;
    }

    surface.Draw(*device, [&](ID2D1DeviceContext* context, float width, float height) {
        const float o = kShadowDip;
        const D2D1_RECT_F panel = D2D1::RectF(o, o, width - o, height - o);
        ui::DrawGlassShadow(context, panel, ui::kPreviewRadiusDip, 0.03f, 8.0f);
        ui::DrawGlass(context, panel, ui::kPreviewRadiusDip);

        ComPtr<ID2D1SolidColorBrush> text, dim, wash, backing;
        context->CreateSolidColorBrush(bruma::ui::theme::Overlay(0.93f), text.GetAddressOf());
        context->CreateSolidColorBrush(bruma::ui::theme::Overlay(0.56f), dim.GetAddressOf());
        context->CreateSolidColorBrush(bruma::ui::theme::Overlay(0.09f), wash.GetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(bruma::ui::theme::BarBg.r, bruma::ui::theme::BarBg.g, bruma::ui::theme::BarBg.b, 0.88f * bruma::ui::theme::Surface().a), backing.GetAddressOf());

        for (size_t i = 0; i < layout.cards.size(); ++i) {
            const ui::PreviewCard& card = layout.cards[i];
            const bool hotCard = (hot.kind == ui::PreviewHit::Card || hot.kind == ui::PreviewHit::Close) && hot.index == static_cast<int>(i);
            if (hotCard) ui::FillPill(context, wash.Get(), ui::RoundedRect(Shift(card.card, o, o), 12.0f));
            ui::FillPill(context, backing.Get(), ui::RoundedRect(Shift(card.thumb, o, o), 6.0f));

            const D2D1_RECT_F title = Shift(card.title, o + 8.0f, o);
            const std::wstring& name = i < titles.size() ? titles[i] : std::wstring();
            context->DrawText(name.c_str(), static_cast<UINT32>(name.size()), titleFormat.Get(),
                              D2D1::RectF(title.left, title.top, title.right, title.bottom), text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

            const D2D1_RECT_F close = Shift(card.close, o, o);
            const bool hotClose = hot.kind == ui::PreviewHit::Close && hot.index == static_cast<int>(i);
            if (hotClose) {
                context->FillEllipse(D2D1::Ellipse(D2D1::Point2F((close.left + close.right) / 2.0f, (close.top + close.bottom) / 2.0f),
                                                   ui::kPreviewCloseDip / 2.0f, ui::kPreviewCloseDip / 2.0f), wash.Get());
            }
            context->DrawText(kGlyphClose, 1, glyphFormat.Get(), close, hotClose ? text.Get() : dim.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }

        if (layout.hasMedia && hasMedia) {
            ui::FillPill(context, wash.Get(), ui::RoundedRect(Shift(layout.media, o, o), 14.0f));
            const D2D1_RECT_F area = Shift(layout.mediaText, o, o);
            const std::wstring& title = source.title.empty() ? source.name : source.title;
            context->DrawText(title.c_str(), static_cast<UINT32>(title.size()), nameFormat.Get(),
                              D2D1::RectF(area.left, area.top + 6.0f, area.right, area.top + 28.0f), text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            const std::wstring& artist = source.artist.empty() ? source.name : source.artist;
            context->DrawText(artist.c_str(), static_cast<UINT32>(artist.size()), artistFormat.Get(),
                              D2D1::RectF(area.left, area.top + 27.0f, area.right, area.bottom - 6.0f), dim.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);

            const auto button = [&](const D2D1_RECT_F& rect, ui::PreviewHit kind, const wchar_t* glyph) {
                const D2D1_RECT_F r = Shift(rect, o, o);
                const bool hotButton = hot.kind == kind;
                if (hotButton) {
                    context->FillEllipse(D2D1::Ellipse(D2D1::Point2F((r.left + r.right) / 2.0f, (r.top + r.bottom) / 2.0f),
                                                       ui::kPreviewButtonDip / 2.0f, ui::kPreviewButtonDip / 2.0f), wash.Get());
                }
                context->DrawText(glyph, 1, glyphFormat.Get(), r, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
            };
            button(layout.previous, ui::PreviewHit::Previous, kGlyphPrevious);
            button(layout.playPause, ui::PreviewHit::PlayPause, source.playing ? kGlyphPause : kGlyphPlay);
            button(layout.next, ui::PreviewHit::Next, kGlyphNext);
        }
    });
}

LRESULT CALLBACK DockPreview::Impl::WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        auto* self = static_cast<Impl*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        self->hwnd = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, wParam, lParam);

    switch (message) {
    case WM_TIMER:
        if (wParam == kTickTimer) self->Tick();
        return 0;
    case WM_MOUSEMOVE: {
        if (!self->tracking) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
            self->tracking = TrackMouseEvent(&track) != FALSE;
        }
        const float scale = self->Dpi() / 96.0f;
        const ui::PreviewTarget target = self->layout.HitTest(GET_X_LPARAM(lParam) / scale - kShadowDip, GET_Y_LPARAM(lParam) / scale - kShadowDip);
        if (target.kind != self->hot.kind || target.index != self->hot.index) {
            self->hot = target;
            self->Paint();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        self->tracking = false;
        if (self->hot.kind != ui::PreviewHit::None) {
            self->hot = {};
            self->Paint();
        }
        return 0;
    case WM_LBUTTONUP:
        self->Click();
        return 0;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_DPICHANGED:
    case WM_DISPLAYCHANGE:
        self->Hide();
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

DockPreview::DockPreview() : impl_(std::make_unique<Impl>()) {}

DockPreview::~DockPreview() { Destroy(); }

bool DockPreview::Create(HINSTANCE instance, gfx::Device& device, platform::Media* media, std::function<bool()> pointerOnDock) {
    impl_->instance = instance;
    impl_->device = &device;
    impl_->media = media;
    impl_->pointerOnDock = std::move(pointerOnDock);
    if (impl_->hwnd) return true;
    return impl_->Create();
}

void DockPreview::Destroy() {
    if (!impl_->hwnd) return;
    impl_->Hide();
    impl_->surface.Detach(*impl_->device);
    DestroyWindow(impl_->hwnd);
    impl_->hwnd = nullptr;
}

void DockPreview::Show(const PreviewRequest& request) {
    if (impl_->hwnd) impl_->Load(request);
}

void DockPreview::Hide() { impl_->Hide(); }

bool DockPreview::Visible() const { return impl_->visible; }

} // namespace bruma::shell

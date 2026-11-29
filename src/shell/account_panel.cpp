#include "shell/account_panel.h"

#include <algorithm>

#include "core/i18n.h"
#include "core/names.h"
#include "platform/app_launch.h"
#include "platform/focus.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;
using core::i18n::Tr;

namespace {

constexpr wchar_t kClassName[] = L"BrumaAccount";

constexpr float kRadius = 12.0f;
constexpr float kStrokeWidth = 1.0f;
constexpr float kChipRadius = 8.0f;
constexpr float kChipTextInset = 10.0f;
constexpr float kButtonRadius = 8.0f;
constexpr float kGapDip = th::BarMarginY;

// `from` moved `amount` of the way towards `to`, opaque.
D2D1_COLOR_F Mix(const D2D1_COLOR_F& from, const D2D1_COLOR_F& to, float amount) {
    return D2D1::ColorF(from.r + (to.r - from.r) * amount, from.g + (to.g - from.g) * amount,
                        from.b + (to.b - from.b) * amount, 1.0f);
}

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

} // namespace

bool AccountPanel::Create(gfx::Device& device, HINSTANCE instance,
                          const platform::UserAccount& account) {
    device_ = &device;
    account_ = &account;
    layout_ = ui::ComputeAccountPanelLayout();

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf())))) {
        return false;
    }
    const auto make = [&](float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                          ComPtr<IDWriteTextFormat>& out) {
        if (FAILED(dwrite_->CreateTextFormat(th::UiFont, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                             out.GetAddressOf())) ||
            FAILED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) ||
            FAILED(out->SetTextAlignment(align)) ||
            FAILED(out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP))) {
            return false;
        }
        // A long name or computer name ends in an ellipsis instead of spilling out.
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(dwrite_->CreateEllipsisTrimmingSign(out.Get(), ellipsis.GetAddressOf()))) {
            out->SetTrimming(&trimming, ellipsis.Get());
        }
        return true;
    };
    if (!make(16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING, title_) ||
        !make(th::TextSize, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_LEADING, body_) ||
        !make(th::TextSize, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER, chip_) ||
        !make(26.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER, initials_)) {
        return false;
    }

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // No WS_EX_NOACTIVATE: the panel is a flyout and has to take the foreground.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOREDIRECTIONBITMAP,
                            kClassName, L"BrumaAccount", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                            instance, this);
    return hwnd_ != nullptr;
}

float AccountPanel::Dpi() const {
    const UINT dpi = hwnd_ ? GetDpiForWindow(hwnd_) : 0;
    return dpi ? static_cast<float>(dpi) : 96.0f;
}

ID2D1Bitmap* AccountPanel::PictureBitmap(ID2D1DeviceContext* context) {
    const std::vector<uint8_t>& pixels = account_->Pixels();
    const int px = account_->PicturePx();
    if (!picture_ && !pixels.empty() && px > 0) {
        context->CreateBitmap(
            D2D1::SizeU(px, px), pixels.data(), px * 4,
            D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            picture_.GetAddressOf());
    }
    return picture_.Get();
}

bool AccountPanel::Show(float dpi, const RECT& iconPx, const RECT& barPx) {
    if (!hwnd_ || !device_ || !account_) return false;

    layout_ = ui::ComputeAccountPanelLayout();
    // Every account has its own sky, the same one each time.
    sky_ = ui::ComputeBannerSky(ui::SkySeed(account_->Login()), layout_.widthDip,
                                layout_.banner.bottom - layout_.banner.top);
    hoverButton_ = false;
    // The picture may have arrived or changed since the last opening.
    picture_.Reset();

    const auto px = [dpi](float dip) {
        return MulDiv(static_cast<int>(dip), static_cast<int>(dpi), 96);
    };
    const int widthPx = px(layout_.widthDip);
    const int heightPx = px(layout_.heightDip);
    int left = iconPx.left;
    int top = barPx.bottom + px(kGapDip);

    const HMONITOR monitor = MonitorFromRect(&barPx, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info)) {
        const int margin = px(th::BarMarginX);
        left = std::clamp(left, static_cast<int>(info.rcMonitor.left) + margin,
                          static_cast<int>(info.rcMonitor.right) - margin - widthPx);
        top = std::clamp(top, static_cast<int>(info.rcMonitor.top) + margin,
                         static_cast<int>(info.rcMonitor.bottom) - margin - heightPx);
    }

    motion_.Cancel(hwnd_);
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx, SWP_NOACTIVATE);
    Paint();
    motion_.Prepare(*device_, surface_, PanelMotion::PivotFor(iconPx, left, widthPx));
    SetWindowPos(hwnd_, HWND_TOPMOST, left, top, widthPx, heightPx,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // Taking the foreground is what closes the panel on a click outside and routes
    // Escape to it (see platform/focus.h).
    platform::BringToFront(hwnd_);
    visible_ = surface_.Valid();
    if (visible_) motion_.Open(hwnd_, *device_, surface_);
    return visible_;
}

void AccountPanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    if (!motion_.Close(hwnd_, *device_, surface_)) ShowWindow(hwnd_, SW_HIDE);
}

void AccountPanel::Paint() {
    if (!device_ || !hwnd_) return;

    RECT client{};
    GetClientRect(hwnd_, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, client.right, client.bottom, Dpi())) return;
    } else if (!surface_.Resize(*device_, client.right, client.bottom)) {
        return;
    }

    surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> background, border, group, accent, accentSoft, dim, text,
            onAccent, shine;
        context->CreateSolidColorBrush(th::Surface(), background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::GroupBg, group.GetAddressOf());
        context->CreateSolidColorBrush(th::Accent, accent.GetAddressOf());
        context->CreateSolidColorBrush(th::AccentSoft, accentSoft.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBg, onAccent.GetAddressOf());
        context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f), shine.GetAddressOf());

        // Half the stroke would be clipped if the border sat on the surface edge.
        const float half = kStrokeWidth * 0.5f;
        const D2D1_RECT_F bounds = D2D1::RectF(half, half, width - half, height - half);
        ui::FillPill(context, background.Get(), ui::RoundedRect(bounds, kRadius));

        // The banner: rounded at the top only, so the rounded rect runs past its lower
        // edge and the panel colour covers the overshoot.
        const D2D1_RECT_F banner = layout_.banner;
        // Night at the top, the shell's teal towards the horizon.
        const D2D1_GRADIENT_STOP skyStops[2] = {{0.0f, Mix(th::BarBg, th::Accent, 0.16f)},
                                                {1.0f, Mix(th::BarBg, th::Accent, 0.58f)}};
        ComPtr<ID2D1GradientStopCollection> skyCollection;
        ComPtr<ID2D1LinearGradientBrush> skyBrush;
        if (SUCCEEDED(context->CreateGradientStopCollection(skyStops, 2,
                                                            skyCollection.GetAddressOf()))) {
            context->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties(D2D1::Point2F(0.0f, banner.top),
                                                    D2D1::Point2F(0.0f, banner.bottom)),
                skyCollection.Get(), skyBrush.GetAddressOf());
        }
        ui::FillPill(context, skyBrush ? static_cast<ID2D1Brush*>(skyBrush.Get()) : accentSoft.Get(),
                     ui::RoundedRect(D2D1::RectF(bounds.left, bounds.top, bounds.right,
                                                 banner.bottom + kRadius),
                                     kRadius));
        context->FillRectangle(
            D2D1::RectF(bounds.left, banner.bottom, bounds.right, banner.bottom + kRadius),
            background.Get());

        // Mist along the horizon, then the stars, kept inside the banner.
        context->PushAxisAlignedClip(D2D1::RectF(bounds.left, bounds.top, bounds.right, banner.bottom),
                                     D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        for (const ui::SkyMist& mist : sky_.mist) {
            const D2D1_GRADIENT_STOP mistStops[2] = {
                {0.0f, D2D1::ColorF(0.78f, 0.93f, 0.96f, mist.alpha)},
                {1.0f, D2D1::ColorF(0.78f, 0.93f, 0.96f, 0.0f)}};
            ComPtr<ID2D1GradientStopCollection> mistCollection;
            ComPtr<ID2D1RadialGradientBrush> mistBrush;
            if (FAILED(context->CreateGradientStopCollection(mistStops, 2,
                                                             mistCollection.GetAddressOf()))) {
                continue;
            }
            if (SUCCEEDED(context->CreateRadialGradientBrush(
                    D2D1::RadialGradientBrushProperties(D2D1::Point2F(mist.x, mist.y),
                                                        D2D1::Point2F(0.0f, 0.0f), mist.radiusX,
                                                        mist.radiusY),
                    mistCollection.Get(), mistBrush.GetAddressOf()))) {
                context->FillEllipse(D2D1::Ellipse(D2D1::Point2F(mist.x, mist.y), mist.radiusX,
                                                   mist.radiusY),
                                     mistBrush.Get());
            }
        }
        ComPtr<ID2D1SolidColorBrush> starBrush;
        context->CreateSolidColorBrush(D2D1::ColorF(0.92f, 0.97f, 1.0f, 1.0f),
                                       starBrush.GetAddressOf());
        for (const ui::SkyStar& star : sky_.stars) {
            starBrush->SetOpacity(star.alpha);
            ui::DrawDot(context, starBrush.Get(), D2D1::Point2F(star.x, star.y), star.radius);
        }
        context->PopAxisAlignedClip();

        // The avatar sits in a ring of panel colour where it overlaps the banner.
        const D2D1_RECT_F box = layout_.avatar;
        const float radius = (box.right - box.left) * 0.5f;
        const D2D1_POINT_2F center =
            D2D1::Point2F((box.left + box.right) * 0.5f, (box.top + box.bottom) * 0.5f);
        ui::DrawDot(context, background.Get(), center, radius + ui::kAccountAvatarRingDip);
        if (ID2D1Bitmap* picture = PictureBitmap(context)) {
            ui::FillEllipseWithBitmap(context, picture, D2D1::Ellipse(center, radius, radius));
        } else {
            ui::DrawDot(context, accentSoft.Get(), center, radius);
            const std::wstring letters = core::Initials(account_->Name());
            context->DrawText(letters.c_str(), static_cast<UINT32>(letters.size()), initials_.Get(),
                              box, text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }

        const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format,
                                  const D2D1_RECT_F& rect, ID2D1Brush* brush) {
            context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect, brush,
                              D2D1_DRAW_TEXT_OPTIONS_CLIP);
        };

        drawText(account_->Name(), title_.Get(), layout_.name, text.Get());
        drawText(account_->Principal().empty() ? L"@" + account_->Login() : account_->Principal(),
                 body_.Get(), layout_.handle, dim.Get());

        const auto drawChip = [&](const D2D1_RECT_F& rect, const std::wstring& value) {
            ui::FillPill(context, group.Get(), ui::RoundedRect(rect, kChipRadius));
            drawText(value, chip_.Get(),
                     D2D1::RectF(rect.left + kChipTextInset, rect.top, rect.right - kChipTextInset,
                                 rect.bottom),
                     dim.Get());
        };
        drawChip(layout_.accountChip, core::AccountLabel(account_->Principal()));
        drawChip(layout_.deviceChip, account_->Device());

        ui::FillPill(context, accent.Get(), ui::RoundedRect(layout_.button, kButtonRadius));
        if (hoverButton_) {
            ui::FillPill(context, shine.Get(), ui::RoundedRect(layout_.button, kButtonRadius));
        }
        drawText(Tr(L"Account settings"), chip_.Get(), layout_.button, onAccent.Get());

        ui::StrokePill(context, border.Get(), ui::RoundedRect(bounds, kRadius), kStrokeWidth);
    });
}

LRESULT CALLBACK AccountPanel::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<AccountPanel*>(create->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }

    auto* self = reinterpret_cast<AccountPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, message, wParam, lParam);
    return self->Handle(message, wParam, lParam);
}

LRESULT AccountPanel::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
    const float scale = 96.0f / Dpi();
    const float xDip = static_cast<float>(static_cast<short>(LOWORD(lParam))) * scale;
    const float yDip = static_cast<float>(static_cast<short>(HIWORD(lParam))) * scale;

    switch (message) {
    case WM_TIMER:
        if (motion_.OnTimer(hwnd_, wParam)) return 0;
        break;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(hwnd_, &paint);
        EndPaint(hwnd_, &paint);
        return 0;
    }
    case WM_ACTIVATE:
        // Losing activation is the click-away: the panel has no other close.
        if (LOWORD(wParam) == WA_INACTIVE) Hide();
        return 0;
    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            Hide();
            return 0;
        }
        break;
    case WM_LBUTTONDOWN:
        if (Inside(layout_.button, xDip, yDip)) {
            Hide();
            platform::OpenSettingsPage(L"ms-settings:yourinfo");
            return 0;
        }
        break;
    case WM_MOUSEMOVE: {
        if (!trackingLeave_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd_, 0};
            trackingLeave_ = TrackMouseEvent(&track) != FALSE;
        }
        const bool over = Inside(layout_.button, xDip, yDip);
        if (over != hoverButton_) {
            hoverButton_ = over;
            Paint();
        }
        break;
    }
    case WM_MOUSELEAVE:
        trackingLeave_ = false;
        if (hoverButton_) {
            hoverButton_ = false;
            Paint();
        }
        return 0;
    case WM_DPICHANGED: {
        const auto* target = reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(hwnd_, nullptr, target->left, target->top, target->right - target->left,
                     target->bottom - target->top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (device_) surface_.Detach(*device_);
        Paint();
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

} // namespace bruma::shell

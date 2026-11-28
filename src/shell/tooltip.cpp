#include "shell/tooltip.h"

#include <cmath>

#include "core/tooltip_place.h"
#include "ui/primitives.h"
#include "ui/theme.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr wchar_t kClassName[] = L"BrumaTooltip";
constexpr UINT_PTR kDelayTimer = 1;
constexpr UINT kDelayMs = 600;
constexpr float kPadDip = 8.0f;
constexpr float kHintGapDip = 10.0f;
constexpr float kRadius = 6.0f;
constexpr float kGapDip = 6.0f; // between the control and the tip

float MeasureWidth(IDWriteFactory* factory, IDWriteTextFormat* format, const std::wstring& text, float* height) {
    ComPtr<IDWriteTextLayout> layout;
    if (text.empty() ||
        FAILED(factory->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, 4000.0f, 100.0f, &layout))) {
        return 0.0f;
    }
    DWRITE_TEXT_METRICS metrics{};
    layout->GetMetrics(&metrics);
    if (height) *height = std::max(*height, metrics.height);
    return metrics.widthIncludingTrailingWhitespace;
}

} // namespace

Tooltip::~Tooltip() {
    if (hwnd_) DestroyWindow(hwnd_);
}

bool Tooltip::Create(gfx::Device& device, HINSTANCE instance) {
    device_ = &device;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dwrite_.GetAddressOf()))) ||
        FAILED(dwrite_->CreateTextFormat(th::UiFont, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL,
                                         DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", text_.GetAddressOf()))) {
        return false;
    }
    text_->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = WndProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_NOREDIRECTIONBITMAP |
                                WS_EX_TRANSPARENT,
                            kClassName, L"BrumaTooltip", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, this);
    return hwnd_ != nullptr;
}

void Tooltip::Hover(const std::wstring& text, const std::wstring& hint, const RECT& anchor) {
    if (!hwnd_) return;
    if (text.empty()) return Hide();
    const bool same = (pending_ || visible_) && text == label_ && hint == hint_ && EqualRect(&anchor, &anchor_);
    if (same) return;
    Hide();
    label_ = text;
    hint_ = hint;
    anchor_ = anchor;
    pending_ = true;
    SetTimer(hwnd_, kDelayTimer, kDelayMs, nullptr);
}

void Tooltip::Hide() {
    if (!hwnd_) return;
    KillTimer(hwnd_, kDelayTimer);
    pending_ = false;
    if (visible_) ShowWindow(hwnd_, SW_HIDE);
    visible_ = false;
    label_.clear();
    hint_.clear();
}

void Tooltip::Show() {
    pending_ = false;
    // Park on the control first so the window takes that monitor's scale.
    SetWindowPos(hwnd_, HWND_TOPMOST, anchor_.left, anchor_.top, 1, 1, SWP_NOACTIVATE);
    const UINT dpiValue = GetDpiForWindow(hwnd_);
    const float dpi = dpiValue ? static_cast<float>(dpiValue) : 96.0f;
    const float scale = dpi / 96.0f;

    float heightDip = 0.0f;
    const float labelW = MeasureWidth(dwrite_.Get(), text_.Get(), label_, &heightDip);
    const float hintW = MeasureWidth(dwrite_.Get(), text_.Get(), hint_, &heightDip);
    const float widthDip = kPadDip * 2 + labelW + (hintW > 0 ? kHintGapDip + hintW : 0.0f);
    const int widthPx = static_cast<int>(std::ceil(widthDip * scale));
    const int heightPx = static_cast<int>(std::ceil((heightDip + 10.0f) * scale));

    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromRect(&anchor_, MONITOR_DEFAULTTONEAREST), &info);
    const core::TipRect spot = core::PlaceTooltip({anchor_.left, anchor_.top, anchor_.right, anchor_.bottom}, widthPx,
                                                  heightPx, {info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right,
                                                             info.rcMonitor.bottom},
                                                  static_cast<int>(kGapDip * scale));
    SetWindowPos(hwnd_, HWND_TOPMOST, spot.left, spot.top, widthPx, heightPx, SWP_NOACTIVATE);
    Paint(widthPx, heightPx);
    if (!surface_.Valid()) return;
    SetWindowPos(hwnd_, HWND_TOPMOST, spot.left, spot.top, widthPx, heightPx, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    visible_ = true;
}

void Tooltip::Paint(int widthPx, int heightPx) {
    const UINT dpiValue = GetDpiForWindow(hwnd_);
    const float dpi = dpiValue ? static_cast<float>(dpiValue) : 96.0f;
    if (!surface_.Valid()) {
        if (!surface_.Attach(*device_, hwnd_, widthPx, heightPx, dpi)) return;
    } else if (!surface_.Resize(*device_, widthPx, heightPx)) {
        return;
    }
    surface_.Draw(*device_, [&](ID2D1DeviceContext* context, float width, float height) {
        ComPtr<ID2D1SolidColorBrush> background, border, text, dim;
        context->CreateSolidColorBrush(th::BarBg, background.GetAddressOf());
        context->CreateSolidColorBrush(th::BarBorder, border.GetAddressOf());
        context->CreateSolidColorBrush(th::Text, text.GetAddressOf());
        context->CreateSolidColorBrush(th::TextDim, dim.GetAddressOf());
        const D2D1_ROUNDED_RECT card = D2D1::RoundedRect(D2D1::RectF(0.5f, 0.5f, width - 0.5f, height - 0.5f), kRadius, kRadius);
        context->FillRoundedRectangle(card, background.Get());
        context->DrawRoundedRectangle(card, border.Get(), 1.0f);

        text_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        text_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
        float unused = 0.0f;
        const float labelW = MeasureWidth(dwrite_.Get(), text_.Get(), label_, &unused);
        context->DrawText(label_.c_str(), static_cast<UINT32>(label_.size()), text_.Get(),
                          D2D1::RectF(kPadDip, 0, width - kPadDip, height), text.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        if (!hint_.empty()) {
            context->DrawText(hint_.c_str(), static_cast<UINT32>(hint_.size()), text_.Get(),
                              D2D1::RectF(kPadDip + labelW + kHintGapDip, 0, width - kPadDip, height), dim.Get(),
                              D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    });
}

LRESULT CALLBACK Tooltip::WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* self = reinterpret_cast<Tooltip*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self && message == WM_TIMER && wParam == kDelayTimer) {
        KillTimer(hwnd, kDelayTimer);
        if (self->pending_) self->Show();
        return 0;
    }
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    if (message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace bruma::shell

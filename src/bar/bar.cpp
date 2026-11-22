#include "bar.h"
#include "../theme.h"

#include <algorithm>

namespace bar {

using Microsoft::WRL::ComPtr;

namespace {

constexpr float kClusterInset = 8.0f;

D2D1_ROUNDED_RECT Rounded(float l, float t, float r, float b, float radius) {
    return D2D1::RoundedRect(D2D1::RectF(l, t, r, b), radius, radius);
}

void FillPill(ID2D1DeviceContext* ctx, ID2D1Brush* brush, D2D1_ROUNDED_RECT rr) {
    ctx->FillRoundedRectangle(rr, brush);
}

void StrokePill(ID2D1DeviceContext* ctx, ID2D1Brush* brush, D2D1_ROUNDED_RECT rr, float width) {
    ctx->DrawRoundedRectangle(rr, brush, width);
}

void TextIn(ID2D1DeviceContext* ctx, const wchar_t* text, IDWriteTextFormat* fmt,
            ID2D1Brush* brush, D2D1_RECT_F rect) {
    if (text && *text) ctx->DrawTextW(text, static_cast<UINT32>(wcslen(text)), fmt, rect, brush);
}

D2D1_RECT_F CenteredBox(float x, float y, float size) {
    return D2D1::RectF(x, y, x + size, y + size);
}

} // namespace

bool Bar::Init(gfx::Device& dev) {
    (void)dev;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(dw_.GetAddressOf())))) {
        return false;
    }

    auto make = [&](const wchar_t* family, float size, DWRITE_TEXT_ALIGNMENT align,
                    ComPtr<IDWriteTextFormat>& out) {
        return SUCCEEDED(dw_->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                               DWRITE_FONT_STYLE_NORMAL,
                                               DWRITE_FONT_STRETCH_NORMAL, size, L"en-us",
                                               out.GetAddressOf())) &&
               SUCCEEDED(out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER)) &&
               SUCCEEDED(out->SetTextAlignment(align));
    };

    if (!make(theme::UiFont, theme::TextSize, DWRITE_TEXT_ALIGNMENT_LEADING, ui_)) return false;
    if (!make(theme::UiFont, theme::TextSize, DWRITE_TEXT_ALIGNMENT_TRAILING, clock_)) return false;
    if (!make(theme::IconFont, theme::IconSize, DWRITE_TEXT_ALIGNMENT_CENTER, icons_)) return false;

    Tick();
    return true;
}

bool Bar::Tick() {
    SYSTEMTIME st{};
    GetLocalTime(&st);

    wchar_t time[64] = L"";
    wchar_t date[64] = L"";
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, time, 64);
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"ddd, MM/dd", date, 64, nullptr);

    wchar_t next[128] = L"";
    swprintf_s(next, L"%s  \u00B7  %s", time, date);

    if (wcscmp(next, clockText_) == 0) return false;
    wcscpy_s(clockText_, next);
    return true;
}

bool Bar::Paint(gfx::Device& dev, gfx::Surface& surface) {
    return surface.Draw(dev, [&](ID2D1DeviceContext* ctx, float W, float) {
        ComPtr<ID2D1SolidColorBrush> bg, border, group, accent, accentSoft, text, dim;
        ctx->CreateSolidColorBrush(theme::BarBg, bg.GetAddressOf());
        ctx->CreateSolidColorBrush(theme::BarBorder, border.GetAddressOf());
        ctx->CreateSolidColorBrush(theme::GroupBg, group.GetAddressOf());
        ctx->CreateSolidColorBrush(theme::Accent, accent.GetAddressOf());
        ctx->CreateSolidColorBrush(theme::AccentSoft, accentSoft.GetAddressOf());
        ctx->CreateSolidColorBrush(theme::Text, text.GetAddressOf());
        ctx->CreateSolidColorBrush(theme::TextDim, dim.GetAddressOf());

        // S1: floating container.
        const float barL = theme::BarMarginX;
        const float barR = W - theme::BarMarginX;
        const float barT = theme::BarMarginY;
        const float barB = barT + theme::BarHeight;
        const auto barRect = Rounded(barL, barT, barR, barB, theme::BarRadius);
        FillPill(ctx, bg.Get(), barRect);
        StrokePill(ctx, border.Get(), barRect, 1.0f);

        const float midY = (barT + barB) * 0.5f;
        const float pillT = midY - theme::GroupHeight * 0.5f;
        const float pillB = midY + theme::GroupHeight * 0.5f;

        // ---- Left cluster: launcher + clipboard + workspace dots ----
        {
            float x = barL + kClusterInset;
            const float iconSlot = theme::IconSize;
            const float dot = 3.0f;
            const float width = theme::PadX * 2 + 8.0f + theme::Gap + iconSlot + theme::Gap +
                                dot * 2 + 3.0f + theme::Gap + dot * 2;
            FillPill(ctx, group.Get(), Rounded(x, pillT, x + width, pillB, theme::GroupRadius));

            float cx = x + theme::PadX;
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + 4.0f, midY), 4.0f, 4.0f),
                             accent.Get());
            cx += 8.0f + theme::Gap;
            TextIn(ctx, theme::glyph::Clipboard, icons_.Get(), text.Get(),
                   CenteredBox(cx, midY - iconSlot * 0.5f, iconSlot));
            cx += iconSlot + theme::Gap;
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + dot, midY), dot, dot), dim.Get());
            cx += dot * 2.0f + 3.0f + theme::Gap;
            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx + dot, midY), dot, dot), dim.Get());
        }

        // ---- Right cluster: clock + system pill + power ----
        {
            float right = barR - kClusterInset;

            const float powerSlot = 16.0f;
            TextIn(ctx, theme::glyph::Power, icons_.Get(), dim.Get(),
                   CenteredBox(right - powerSlot, midY - powerSlot * 0.5f, powerSlot));
            right -= powerSlot + theme::Gap;

            const wchar_t* sys[] = {theme::glyph::Volume, theme::glyph::Settings,
                                    theme::glyph::Bluetooth, theme::glyph::Network};
            constexpr int kCount = 4;
            const float pillW = theme::PadX * 2 + theme::IconSize * kCount +
                                theme::Gap * (kCount - 1);
            const float pillL = right - pillW;
            FillPill(ctx, group.Get(), Rounded(pillL, pillT, right, pillB, theme::GroupRadius));

            float ix = pillL + theme::PadX;
            for (int i = 0; i < kCount; ++i) {
                TextIn(ctx, sys[i], icons_.Get(), text.Get(),
                       CenteredBox(ix, midY - theme::IconSize * 0.5f, theme::IconSize));
                ix += theme::IconSize + theme::Gap;
            }

            right = pillL - theme::Gap * 2.0f;
            const float clockW = 150.0f;
            TextIn(ctx, clockText_, clock_.Get(), text.Get(),
                   D2D1::RectF(right - clockW, midY - 10.0f, right, midY + 10.0f));
        }

        // ---- Center: media ----
        {
            const float art = 20.0f;
            const float lineW = 96.0f;
            const float button = 22.0f;
            const float total = art + theme::Gap + lineW + theme::Gap + button + theme::Gap + 18.0f;
            float x = (W - total) * 0.5f;

            ctx->FillRoundedRectangle(Rounded(x, midY - art * 0.5f, x + art, midY + art * 0.5f,
                                              4.0f),
                                      accentSoft.Get());
            x += art + theme::Gap;

            for (int i = 0; i < 12; ++i) {
                const float dx = x + i * 8.0f;
                const float r = (i == 8) ? 2.2f : 1.3f;
                ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(dx, midY), r, r),
                                 (i < 8) ? dim.Get() : accent.Get());
            }
            x += lineW + theme::Gap;

            ctx->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x + button * 0.5f, midY),
                                           button * 0.5f, button * 0.5f),
                             accent.Get());
            TextIn(ctx, theme::glyph::Pause, icons_.Get(), bg.Get(),
                   CenteredBox(x, midY - 9.0f, button));
            x += button + theme::Gap;

            TextIn(ctx, theme::glyph::Play, icons_.Get(), dim.Get(),
                   CenteredBox(x, midY - 9.0f, 18.0f));
        }
    });
}

} // namespace bar
